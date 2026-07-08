# -*- coding: utf-8 -*-
import zipfile, re, sys, os
sys.stdout.reconfigure(encoding='utf-8')
fp = r'C:\Users\Lenovo\Desktop\实验报告+课设报告模板\学号全号+姓名--数据结构实验报告1.docx'
xml = zipfile.ZipFile(fp).read('word/document.xml').decode('utf-8')
rows = re.findall(r'<w:tr[\s>][\s\S]*?</w:tr>', xml)
print('Total rows:', len(rows))
for i, row in enumerate(rows):
    ts = re.findall(r'<w:t[^>]*>([^<]*)</w:t>', row)
    t = ''.join(ts).strip()
    gray = 'F1F1F1' in row
    cells = re.findall(r'<w:tc[\s>][\s\S]*?</w:tc>', row)
    print('r%d gray=%s cells=%d text=%s' % (i+1, gray, len(cells), t[:70] if t else '(empty)'))
