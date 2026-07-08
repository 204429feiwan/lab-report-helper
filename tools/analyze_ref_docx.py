# -*- coding: utf-8 -*-
import os
import re
import sys
import zipfile

def decode_entities(s):
    return s.replace("&lt;", "<").replace("&gt;", ">").replace("&amp;", "&")

def para_text(p):
    texts = re.findall(r"<w:t[^>]*>([^<]*)</w:t>", p)
    return "".join(decode_entities(t) for t in texts).strip()

def row_text(row):
    cells = re.findall(r"<w:tc[\s>][\s\S]*?</w:tc>", row)
    if not cells:
        return ""
    return para_text(cells[-1])

def cell_paragraphs(cell_xml):
    ps = re.findall(r"<w:p[\s>][\s\S]*?</w:p>", cell_xml)
    return [para_text(p) for p in ps if para_text(p)]

def analyze(fp):
    print("=" * 60)
    print(os.path.basename(fp))
    with zipfile.ZipFile(fp) as z:
        xml = z.read("word/document.xml").decode("utf-8")

    rows = re.findall(r"<w:tr[\s>][\s\S]*?</w:tr>", xml)
    print("rows:", len(rows))

    paras = re.findall(r"<w:p[\s>][\s\S]*?</w:p>", xml)
    for p in paras[:10]:
        t = para_text(p)
        if t:
            print("P:", t[:120])

    labels = ["实验目标", "实验环境", "实验内容", "教学实验报告正文", "实验（践）成绩"]
    for i, row in enumerate(rows):
        rt = row_text(row)
        gray = "F1F1F1" in row or "f1f1f1" in row
        if any(l in rt for l in labels) or (gray and rt):
            print(f"R{i} gray={gray} text={rt[:80]}")

    body_start = None
    grade_idx = len(rows)
    for i, row in enumerate(rows):
        rt = row_text(row)
        if "教学实验报告正文" in rt and ("F1F1F1" in row or "f1f1f1" in row):
            body_start = i
        if "实验（践）成绩" in rt or "实验(践)成绩" in rt:
            grade_idx = i
            break

    if body_start is not None:
        print("--- body rows ---")
        for j in range(body_start + 1, grade_idx):
            cells = re.findall(r"<w:tc[\s>][\s\S]*?</w:tc>", rows[j])
            if not cells:
                continue
            c = cells[-1]
            texts = cell_paragraphs(c)
            rpr = re.search(r"<w:rPr>[\s\S]*?</w:rPr>", c)
            rpr_s = rpr.group(0) if rpr else ""
            font = re.search(r'w:eastAsia="([^"]+)"', rpr_s)
            sz = re.search(r'<w:sz w:val="(\d+)"', rpr_s)
            print(
                f"  body R{j}: font={font.group(1) if font else '?'} "
                f"sz={sz.group(1) if sz else '?'} paras={len(texts)} "
                f"chars={sum(len(t) for t in texts)}"
            )
            for t in texts[:5]:
                print("   ", t[:120])
            if len(texts) > 5:
                print("    ...", len(texts) - 5, "more paras")

    for label in ["实验目标", "实验环境", "实验内容"]:
        for i, row in enumerate(rows):
            rt = row_text(row)
            if label in rt and ("F1F1F1" in row or "f1f1f1" in row):
                if i + 1 < len(rows):
                    t = row_text(rows[i + 1])
                    print(f"{label} len={len(t)}: {t[:150]}")
                break

if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    base = r"c:\Users\Lenovo\Desktop\实验报告+课设报告模板"
    for n in range(1, 5):
        fp = os.path.join(base, f"2024184127+孙诚俊--数据结构实验报告{n}.docx")
        if os.path.isfile(fp):
            analyze(fp)
        else:
            print("missing:", fp)
