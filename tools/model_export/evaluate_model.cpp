// Developer-only: exercise the actual C++ tokenizer/ORT/decoder, not Python logits.
#include "inference/onnxBackend.h"
#include "inference/reviewPolicy.h"
#include "common/unicode.h"
#include "export/exportCommon.h"
#include "proofreader/version.h"
#include <QCoreApplication>
#include <QCommandLineParser>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSysInfo>
#include <QDir>
#include <algorithm>
#include <cstdio>
#include <map>
#include <sys/resource.h>

using namespace proofreader;
int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addOptions({{"pack", "Local model directory", "directory"},
        {"context-pack", "Optional companion MLM pack for stage-2 context verification", "directory"},
        {"profile", "precision_guard/balanced/recall_explore", "name", "balanced"},
        {"data", "JSON array of source/target pairs", "file"},
        {"limit", "Maximum examples; 0 means all", "count", "0"},
        {"confidence", "Full-vocabulary probability threshold", "value", "0.85"},
        {"threads", "CPU threads", "count", "2"},
        {"no-confusion", "Ablation only: disable confusion-set filtering"},
        {"strategy", "auto/direct_csc/mlm_mask_verify", "name", "auto"}});
    parser.process(app);
    QFile input(parser.value("data"));
    if (!input.open(QIODevice::ReadOnly)) return 2;
    const auto data = QJsonDocument::fromJson(input.readAll());
    if (!data.isArray() || data.array().isEmpty()) return 2;
    const QString ctxDir = parser.value("context-pack").trimmed();
    const std::string profile = parser.value("profile").trimmed().toStdString();
    std::unique_ptr<OnnxCscBackend> ctxBackend;
    if (!ctxDir.isEmpty()) {
        OnnxRuntimeOptions ctxOpts;
        ctxOpts.threads = parser.value("threads").toInt();
        ctxBackend = std::make_unique<OnnxCscBackend>(ctxDir.toStdString(), ctxOpts);
        if (!ctxBackend->available()) {
            std::fprintf(stderr, "context-pack unavailable: %s\n", ctxBackend->unavailableReason().c_str());
            return 2;
        }
    }
    OnnxRuntimeOptions options;
    options.threads = parser.value("threads").toInt();
    options.minConfidence = parser.value("confidence").toDouble();
    options.requireConfusionSet = !parser.isSet("no-confusion");
    options.inferenceStrategy = parser.value("strategy").toStdString();
    options.accuracyProfile = profile.empty() ? "balanced" : profile;
    options.allowContextRescue = (ctxBackend && ctxBackend->available());
    QElapsedTimer timer; timer.start();
    OnnxCscBackend backend(parser.value("pack").toStdString(), options);
    const double loadMs = timer.nsecsElapsed() / 1e6;
    if (!backend.available()) { std::fprintf(stderr, "%s\n", backend.unavailableReason().c_str()); return 2; }
    int expected = 0, predicted = 0, correct = 0, clean = 0, cleanFalse = 0, cleanEdits = 0, examples = 0;
    uint64_t cleanCharacters = 0;
    std::vector<double> durations;
    QJsonArray details;
    const int limit = parser.value("limit").toInt();
    for (const auto& row : data.array()) {
        if (limit > 0 && examples >= limit) break;
        const auto object = row.toObject();
        const auto source = object.value("source").toString(object.value("original_text").toString()).toStdString();
        const auto target = object.value("target").toString(object.value("correct_text").toString()).toStdString();
        unicode::TextIndex sourceIndex(source), targetIndex(target);
        if (source.empty() || sourceIndex.size() != targetIndex.size()) return 2;
        std::map<uint32_t, std::string> truth;
        for (uint32_t i = 0; i < sourceIndex.size(); ++i)
            if (sourceIndex.at(i) != targetIndex.at(i)) truth[i] = targetIndex.slice(i, i + 1);
        TextBlock block; block.id = "p" + std::to_string(examples); block.textUtf8 = source;
        timer.restart();
        const auto rawIssues = backend.suggest(block);
        const auto rawVerified = inference::verifyCscCandidatesWithContext(
            rawIssues, block, ctxBackend.get(), options.accuracyProfile);
        // Split 2-char merged word issues into character-level truth comparisons while counting exact word edits cleanly
        std::vector<Issue> issues;
        for (const auto& iss : rawVerified) {
            const unicode::TextIndex origTi(iss.original), sugTi(iss.suggestion);
            if (origTi.size() > 1 && origTi.size() == sugTi.size()) {
                for (uint32_t k = 0; k < origTi.size(); ++k) {
                    if (origTi.at(k) == sugTi.at(k)) continue;
                    Issue sub = iss;
                    sub.anchor.span = {iss.anchor.span.startCp + k, iss.anchor.span.startCp + k + 1};
                    sub.original = origTi.slice(k, k + 1);
                    sub.suggestion = sugTi.slice(k, k + 1);
                    issues.push_back(std::move(sub));
                }
            } else {
                issues.push_back(iss);
            }
        }
        durations.push_back(timer.nsecsElapsed() / 1e6);
        if (!backend.available()) { std::fprintf(stderr, "%s\n", backend.unavailableReason().c_str()); return 2; }
        expected += static_cast<int>(truth.size()); predicted += static_cast<int>(issues.size());
        if (truth.empty()) {
            ++clean; cleanCharacters += sourceIndex.size(); cleanEdits += static_cast<int>(issues.size());
            if (!issues.empty()) ++cleanFalse;
        }
        QJsonArray edits;
        for (const auto& issue : issues) {
            const auto found = truth.find(issue.anchor.span.startCp);
            const bool match = found != truth.end() && found->second == issue.suggestion;
            if (match) ++correct;
            edits.append(QJsonObject{{"start_cp", static_cast<int>(issue.anchor.span.startCp)},
                {"original", QString::fromStdString(issue.original)}, {"suggestion", QString::fromStdString(issue.suggestion)}, {"correct", match}});
        }
        details.append(QJsonObject{{"source", QString::fromStdString(source)}, {"target", QString::fromStdString(target)}, {"edits", edits}});
        ++examples;
    }
    std::sort(durations.begin(), durations.end());
    rusage usage{}; getrusage(RUSAGE_SELF, &usage);
    QJsonObject report{{"model_id", QString::fromStdString(backend.modelId())},
        {"software_version", PROOFREADER_VERSION}, {"architecture", QSysInfo::currentCpuArchitecture()},
        {"dataset_sha256", QString::fromStdString(exporter::fileSha256Hex(parser.value("data").toStdString()))},
        {"confusion_sha256", QString::fromStdString(exporter::fileSha256Hex(QDir(parser.value("pack")).filePath("confusion_set.txt").toStdString()))},
        {"model_sha256", QString::fromStdString(backend.manifest().sha256)},
        {"strategy", QString::fromStdString(backend.manifest().normalization)},
        {"accuracy_profile", QString::fromStdString(options.accuracyProfile)},
        {"context_model_id", ctxBackend ? QString::fromStdString(ctxBackend->modelId()) : QString()},
        {"confidence", options.minConfidence}, {"threads", options.threads}, {"examples", examples},
        {"confusion_required", options.requireConfusionSet},
        {"expected_edits", expected}, {"predicted_edits", predicted}, {"correct_edits", correct},
        {"precision", predicted ? double(correct) / predicted : 0}, {"recall", expected ? double(correct) / expected : 0},
        {"clean_examples", clean}, {"clean_false_positives", cleanFalse}, {"session_load_ms", loadMs},
        {"clean_characters", static_cast<double>(cleanCharacters)}, {"clean_false_positive_edits", cleanEdits},
        {"false_edits_per_10000_clean_characters", cleanCharacters ? 10000.0 * cleanEdits / cleanCharacters : 0.0},
        {"sentence_p50_ms", durations[durations.size() / 2]},
        {"sentence_p95_ms", durations[std::min(durations.size() - 1, size_t(durations.size() * 0.95))]},
        {"peak_rss_kib", static_cast<double>(usage.ru_maxrss)}, {"details", details}};
    std::printf("%s\n", QJsonDocument(report).toJson(QJsonDocument::Indented).constData());
}
