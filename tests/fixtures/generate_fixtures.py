#!/usr/bin/env python3
"""生成 P1 所需的确定性 DOCX/TXT 测试夹具（implement.md §P1.2）。

纯标准库实现（zipfile + 手写 OOXML），保证可复现、可离线运行。
生成：
  tests/fixtures/simple.docx          标题 + 正文
  tests/fixtures/cross_run_typo.docx  词跨 Run 拆分（SourceMap 校验）
  tests/fixtures/table_nested.docx    表格 + 嵌套表格 + 合并
  tests/fixtures/mixed_unicode.docx   中英数/emoji/组合字符
  tests/fixtures/header_footer.docx   页眉页脚
  tests/fixtures/image_links.docx     图形对象 + 超链接
  tests/fixtures/tracked_changes.docx 修订（插入/删除）
  tests/fixtures/copy_target.docx     单一 w:t 可回写（导出回写测试）
  tests/fixtures/macro.docx           含 vbaProject.bin（回写应拒绝）
  tests/fixtures/broken_archive.docx  损坏的 ZIP
  tests/fixtures/utf8.txt utf16le.txt utf16be.txt
  tests/security/zip_slip.docx        路径穿越成员（安全测试）
"""
import os
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
SEC = os.path.join(os.path.dirname(HERE), "security")

W = "http://schemas.openxmlformats.org/wordprocessingml/2006/main"
R = "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
W14 = "http://schemas.microsoft.com/office/word/2010/wordml"

CONTENT_TYPES = """<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">
<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>
<Default Extension="xml" ContentType="application/xml"/>
<Override PartName="/word/document.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml"/>
{extras}
</Types>"""

ROOT_RELS = """<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="word/document.xml"/>
</Relationships>"""

DOC_RELS = """<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
{rels}
</Relationships>"""

STYLES = """<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<w:styles xmlns:w="{w}">
<w:style w:type="paragraph" w:styleId="Title1"><w:name w:val="标题 1"/><w:pPr><w:outlineLvl w:val="0"/></w:pPr></w:style>
<w:style w:type="paragraph" w:styleId="BodyText"><w:name w:val="正文文本"/></w:style>
</w:styles>""".format(w=W)


def doc(body, rels=""):
    return (
        '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>'
        '<w:document xmlns:w="%s" xmlns:r="%s" xmlns:w14="%s">'
        "<w:body>%s<w:sectPr/></w:body></w:document>" % (W, R, W14, body)
    )


def para(text_runs, style=None, para_id=None):
    p = '<w:p%s>' % ((' w14:paraId="%s"' % para_id) if para_id else "")
    if style:
        p += "<w:pPr><w:pStyle w:val=%s/></w:pPr>" % style
    p += text_runs + "</w:p>"
    return p


def run(text, attrs=""):
    return "<w:r%s><w:t xml:space=\"preserve\">%s</w:t></w:r>" % (attrs, text)


def write_docx(path, members, ct_extras=""):
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("[Content_Types].xml",
                   CONTENT_TYPES.format(extras=ct_extras))
        z.writestr("_rels/.rels", ROOT_RELS)
        for name, data in members:
            z.writestr(name, data)


def main():
    os.makedirs(SEC, exist_ok=True)

    # 1. simple.docx
    body = (
        para(run("关于系统建设的通知"), style='"Title1"', para_id="10000001")
        + para(run("各相关部门："))
        + para(run("为提升公文质量，现部署智能校审系统建设工作。"))
    )
    write_docx(os.path.join(HERE, "simple.docx"),
               [("word/styles.xml", STYLES), ("word/document.xml", doc(body))])

    # 2. cross_run_typo.docx：错词“己经”拆在两个 w:t 中（wtIndex 1 与 2）
    body = para(run("我") + run("己") + run("经") + run("完成部署工作。"))
    write_docx(os.path.join(HERE, "cross_run_typo.docx"),
               [("word/document.xml", doc(body))])

    # 3. table_nested.docx
    inner_tbl = ("<w:tbl><w:tr><w:tc><w:p>%s</w:p></w:tc></w:tr></w:tbl>"
                 % run("内层单元格"))
    body = (
        "<w:tbl>"
        "<w:tr><w:tc><w:tcPr><w:gridSpan w:val=\"2\"/></w:tcPr>"
        "<w:p>%s</w:p></w:tc></w:tr>"
        "<w:tr>"
        "<w:tc><w:tcPr><w:vMerge w:val=\"restart\"/></w:tcPr>"
        "<w:p>%s</w:p></w:tc>"
        "<w:tc>%s</w:tc>"
        "</w:tr>"
        "</w:tbl>"
        "<w:p>%s</w:p>" % (run("横向合并格"), run("纵向合并格"),
                            inner_tbl, run("表格后正文"))
    )
    write_docx(os.path.join(HERE, "table_nested.docx"),
               [("word/document.xml", doc(body))])

    # 4. mixed_unicode.docx：含 emoji（非 BMP）、组合字符
    body = (
        para(run("混合语言：Alpha-2 βγδ 42% ١٢٣ 🚀 Ä 结束"))
        + para(run("第二段：中文 with English 混排，以及符号 © ± ½。"))
    )
    write_docx(os.path.join(HERE, "mixed_unicode.docx"),
               [("word/document.xml", doc(body))])

    # 5. header_footer.docx
    hdr_rels = (
        '<Relationship Id="rId10" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/header" Target="header1.xml"/>'
        '<Relationship Id="rId11" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/footer" Target="footer1.xml"/>'
    )
    document = (
        '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>'
        '<w:document xmlns:w="%s" xmlns:r="%s" xmlns:w14="%s"><w:body>'
        "<w:p>%s</w:p>"
        '<w:sectPr>'
        '<w:headerReference w:type="default" r:id="rId10"/>'
        '<w:footerReference w:type="default" r:id="rId11"/>'
        "</w:sectPr>"
        "</w:body></w:document>" % (W, R, W14, run("正文内容段落。"))
    )
    header = (
        '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>'
        '<w:hdr xmlns:w="%s"><w:p>%s</w:p></w:hdr>' % (W, run("页眉文本 HEADER"))
    )
    footer = (
        '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>'
        '<w:ftr xmlns:w="%s"><w:p>%s</w:p></w:ftr>' % (W, run("页脚文本 FOOTER"))
    )
    ct = (
        '<Override PartName="/word/header1.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.header+xml"/>'
        '<Override PartName="/word/footer1.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.footer+xml"/>'
    )
    write_docx(
        os.path.join(HERE, "header_footer.docx"),
        [("word/document.xml", document),
         ("word/header1.xml", header),
         ("word/footer1.xml", footer),
         ("word/_rels/document.xml.rels", DOC_RELS.format(rels=hdr_rels))],
        ct_extras=ct,
    )

    # 6. image_links.docx：drawing + 超链接
    link_rels = (
        '<Relationship Id="rId20" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/hyperlink" '
        'Target="http://example.invalid/external" TargetMode="External"/>'
    )
    drawing = (
        '<w:drawing><wp:inline xmlns:wp="http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing">'
        "<wp:extent cx=\"100\" cy=\"100\"/>"
        '<a:graphic xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main"/></wp:inline></w:drawing>'
    )
    body = (
        para(run("前文") + "<w:r>" + drawing + "</w:r>" + run("后文"))
        + para('<w:hyperlink r:id="rId20">' + run("外部链接文字") + "</w:hyperlink>")
    )
    write_docx(os.path.join(HERE, "image_links.docx"),
               [("word/document.xml", doc(body)),
                ("word/_rels/document.xml.rels", DOC_RELS.format(rels=link_rels))])

    # 7. tracked_changes.docx
    body = (
        para(run("保留原文，")
             + '<w:ins w:id="1" w:author="A" w:date="2026-01-01T00:00:00Z">'
             + run("新增插入文本")
             + "</w:ins>")
        + para('<w:del w:id="2" w:author="A" w:date="2026-01-01T00:00:00Z">'
               '<w:r><w:delText xml:space="preserve">被删除的文本</w:delText></w:r>'
               "</w:del>"
               + run("以及保留尾部。"))
    )
    write_docx(os.path.join(HERE, "tracked_changes.docx"),
               [("word/document.xml", doc(body))])

    # 8. copy_target.docx：单一 w:t 段落，含可确定性回写的重复标点（导出回写测试）。
    # 仅一个 w:r / 一个 w:t，保证回写目标落在单个 w:t 内（可应用）。
    body = para(run("研究，，决定部署。"))
    write_docx(os.path.join(HERE, "copy_target.docx"),
               [("word/document.xml", doc(body))])

    # 9. macro.docx：含 vbaProject.bin（导出回写应整体拒绝）
    with zipfile.ZipFile(os.path.join(HERE, "macro.docx"), "w",
                         zipfile.ZIP_DEFLATED) as z:
        z.writestr("[Content_Types].xml",
                   CONTENT_TYPES.format(extras=""))
        z.writestr("_rels/.rels", ROOT_RELS)
        z.writestr("word/document.xml", doc(para(run("含宏文档正文。"))))
        # 最小 OLE2 魔数，仅用于触发成员名判定
        z.writestr("vbaProject.bin", b"\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1")

    # 10. broken_archive.docx：截断的 ZIP
    p = os.path.join(HERE, "broken_archive.docx")
    with open(p, "wb") as f:
        f.write(b"PK\x03\x04\x14\x00\x00\x00\x00\x00garbage-not-a-zip")

    # TXT 夹具
    with open(os.path.join(HERE, "utf8.txt"), "wb") as f:
        f.write(b"\xef\xbb\xbf" + "第一行文本。\n\n第二行文本。\n".encode("utf-8"))
    with open(os.path.join(HERE, "utf16le.txt"), "wb") as f:
        f.write(b"\xff\xfe" + "LE 编码段落。\n\n第二段。".encode("utf-16-le"))
    with open(os.path.join(HERE, "utf16be.txt"), "wb") as f:
        f.write(b"\xfe\xff" + "BE 编码段落。".encode("utf-16-be"))

    # 安全夹具：zip_slip（路径穿越成员）
    with zipfile.ZipFile(os.path.join(SEC, "zip_slip.docx"), "w") as z:
        z.writestr("[Content_Types].xml", CONTENT_TYPES.format(extras=""))
        z.writestr("../evil.xml", "<x/>")
        z.writestr("word/document.xml", doc(para(run("正文"))))

    print("fixtures generated in", HERE)


if __name__ == "__main__":
    main()
