#include "docxhandler.h"

#include "miniz.h"
#include "reportsections.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPair>
#include <QRegularExpression>
#include <QUuid>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {

constexpr char kDocumentEntry[] = "word/document.xml";

QString normalizeZipEntry(const QString &name)
{
    QString normalized = name;
    normalized.replace('\\', '/');
    while (normalized.startsWith("./")) {
        normalized = normalized.mid(2);
    }
    while (normalized.startsWith('/')) {
        normalized = normalized.mid(1);
    }
    return normalized;
}

bool isDocumentXmlEntry(const char *name)
{
    return normalizeZipEntry(QString::fromUtf8(name)) == QLatin1String(kDocumentEntry);
}

bool isZipFile(const QString &filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QByteArray header = file.read(2);
    return header.size() == 2 && header[0] == 'P' && header[1] == 'K';
}

bool makeFileWritable(const QString &filePath)
{
    QFile file(filePath);
    if (!file.exists()) {
        return true;
    }
    const auto perms = file.permissions();
    return file.setPermissions(perms | QFile::WriteOwner | QFile::WriteUser);
}

bool replaceFileAtomically(const QString &sourcePath, const QString &destPath, QString &error)
{
    if (!QFile::exists(sourcePath)) {
        error = QStringLiteral("临时文档不存在");
        return false;
    }

    if (!isZipFile(sourcePath)) {
        error = QStringLiteral("生成的文档格式无效，已中止覆盖原文件");
        return false;
    }

    makeFileWritable(destPath);

#ifdef Q_OS_WIN
    const std::wstring src = sourcePath.toStdWString();
    const std::wstring dst = destPath.toStdWString();
    if (::MoveFileExW(src.c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        return true;
    }

    const DWORD winError = GetLastError();
    if (winError == ERROR_ACCESS_DENIED || winError == ERROR_SHARING_VIOLATION) {
        error = QStringLiteral("文件被占用，请关闭 Word 或等待 OneDrive 同步完成后重试");
        return false;
    }
#endif

    if (QFile::exists(destPath)) {
        error = QStringLiteral("无法原子替换原文件，请关闭 Word 或 OneDrive 后重试：%1").arg(destPath);
        return false;
    }

    if (QFile::rename(sourcePath, destPath)) {
        return true;
    }

    error = QStringLiteral("无法保存修改后的文档：%1").arg(QFile(sourcePath).errorString());
    return false;
}

bool rebuildDocx(const QString &sourcePath, const QString &destPath, const QByteArray &documentXml, QString &error)
{
    const QByteArray srcPath = QDir::toNativeSeparators(QFileInfo(sourcePath).absoluteFilePath()).toUtf8();
    const QByteArray dstPath = QDir::toNativeSeparators(QFileInfo(destPath).absoluteFilePath()).toUtf8();

    if (QFile::exists(destPath)) {
        error = QStringLiteral("临时输出文档已存在，已中止以避免覆盖：%1").arg(destPath);
        return false;
    }

    mz_zip_archive reader{};
    if (!mz_zip_reader_init_file(&reader, srcPath.constData(), 0)) {
        error = QStringLiteral("无法打开 docx（ZIP 读取失败）");
        return false;
    }

    mz_zip_archive writer{};
    if (!mz_zip_writer_init_file(&writer, dstPath.constData(), 0)) {
        mz_zip_reader_end(&reader);
        error = QStringLiteral("无法创建临时 docx");
        return false;
    }

    bool foundDocument = false;
    const mz_uint numFiles = mz_zip_reader_get_num_files(&reader);
    for (mz_uint i = 0; i < numFiles; ++i) {
        mz_zip_archive_file_stat stat{};
        if (!mz_zip_reader_file_stat(&reader, i, &stat)) {
            mz_zip_writer_end(&writer);
            mz_zip_reader_end(&reader);
            QFile::remove(destPath);
            error = QStringLiteral("读取 docx 内部结构失败");
            return false;
        }

        if (isDocumentXmlEntry(stat.m_filename)) {
            foundDocument = true;
            if (!mz_zip_writer_add_mem(&writer,
                                       kDocumentEntry,
                                       documentXml.constData(),
                                       documentXml.size(),
                                       MZ_BEST_COMPRESSION)) {
                mz_zip_writer_end(&writer);
                mz_zip_reader_end(&reader);
                QFile::remove(destPath);
                error = QStringLiteral("写入 document.xml 失败");
                return false;
            }
            continue;
        }

        const QString normalized = normalizeZipEntry(QString::fromUtf8(stat.m_filename));
        if (normalized.isEmpty() || normalized == QLatin1String(".")) {
            continue;
        }

        if (!mz_zip_writer_add_from_zip_reader(&writer, &reader, i)) {
            mz_zip_writer_end(&writer);
            mz_zip_reader_end(&reader);
            QFile::remove(destPath);
            error = QStringLiteral("复制压缩包内容失败：%1").arg(normalized);
            return false;
        }
    }

    if (!foundDocument) {
        mz_zip_writer_end(&writer);
        mz_zip_reader_end(&reader);
        QFile::remove(destPath);
        error = QStringLiteral("文档中缺少 word/document.xml");
        return false;
    }

    if (!mz_zip_writer_finalize_archive(&writer)) {
        mz_zip_writer_end(&writer);
        mz_zip_reader_end(&reader);
        QFile::remove(destPath);
        error = QStringLiteral("完成 docx 打包失败");
        return false;
    }

    mz_zip_writer_end(&writer);
    mz_zip_reader_end(&reader);
    return isZipFile(destPath);
}

QString readDocumentXml(const QString &filePath, QString &error)
{
    if (!isZipFile(filePath)) {
        error = QStringLiteral("该文件不是有效的 docx（ZIP）文档");
        return {};
    }

    const QByteArray srcPath = QDir::toNativeSeparators(QFileInfo(filePath).absoluteFilePath()).toUtf8();
    mz_zip_archive reader{};
    if (!mz_zip_reader_init_file(&reader, srcPath.constData(), 0)) {
        error = QStringLiteral("无法打开 docx（ZIP 读取失败）");
        return {};
    }

    const mz_uint numFiles = mz_zip_reader_get_num_files(&reader);
    for (mz_uint i = 0; i < numFiles; ++i) {
        mz_zip_archive_file_stat stat{};
        if (!mz_zip_reader_file_stat(&reader, i, &stat)) {
            continue;
        }
        if (!isDocumentXmlEntry(stat.m_filename)) {
            continue;
        }

        size_t size = 0;
        void *buffer = mz_zip_reader_extract_to_heap(&reader, i, &size, 0);
        mz_zip_reader_end(&reader);
        if (!buffer || size == 0) {
            mz_free(buffer);
            error = QStringLiteral("无法读取 document.xml");
            return {};
        }

        const QString content = QString::fromUtf8(static_cast<const char *>(buffer), static_cast<int>(size));
        mz_free(buffer);
        return content;
    }

    mz_zip_reader_end(&reader);
    error = QStringLiteral("文档中缺少 word/document.xml");
    return {};
}

bool replaceDocumentXml(const QString &filePath, const QString &xml, QString &error)
{
    const QFileInfo fileInfo(filePath);
    if (!fileInfo.exists() || !fileInfo.isFile()) {
        error = QStringLiteral("文件不存在：%1").arg(filePath);
        return false;
    }

    const QString outputPath = fileInfo.dir().filePath(
        QStringLiteral(".lab_edit_%1.docx").arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));

    if (!rebuildDocx(filePath, outputPath, xml.toUtf8(), error)) {
        QFile::remove(outputPath);
        return false;
    }

    if (!replaceFileAtomically(outputPath, filePath, error)) {
        QFile::remove(outputPath);
        return false;
    }

    return true;
}

QString escapeXml(const QString &text)
{
    QString escaped = text;
    escaped.replace('&', "&amp;");
    escaped.replace('<', "&lt;");
    escaped.replace('>', "&gt;");
    escaped.replace('"', "&quot;");
    escaped.replace('\'', "&apos;");
    return escaped;
}

QString decodeXmlEntities(const QString &text)
{
    QString decoded = text;
    decoded.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    decoded.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    decoded.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
    decoded.replace(QStringLiteral("&apos;"), QStringLiteral("'"));
    decoded.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    return decoded;
}

QString normalizeInlineSpaces(const QString &text)
{
    QString normalized = text;
    normalized.replace(QChar(0x00A0), QLatin1Char(' '));
    normalized.replace(QRegularExpression(QStringLiteral("[ \\t]+")), QStringLiteral(" "));
    return normalized.trimmed();
}

QString normalizeSpacedChineseTitle(const QString &text)
{
    QString compact = text;
    static const QRegularExpression pattern(
        QStringLiteral("([\\u4e00-\\u9fff])\\s+([\\u4e00-\\u9fff])"));
    while (pattern.match(compact).hasMatch()) {
        compact.replace(pattern, QStringLiteral("\\1\\2"));
    }
    return compact.trimmed();
}

QString extractParagraphText(const QString &paragraphXml)
{
    QString text;
    int pos = 0;
    bool hadDrawing = false;

    while (pos < paragraphXml.size()) {
        const int brPos = paragraphXml.indexOf(QStringLiteral("<w:br"), pos);
        const int tabPos = paragraphXml.indexOf(QStringLiteral("<w:tab"), pos);
        const int tPos = paragraphXml.indexOf(QStringLiteral("<w:t"), pos);
        const int drawingPos = paragraphXml.indexOf(QStringLiteral("<w:drawing"), pos);

        int nextPos = paragraphXml.size();
        int kind = -1;
        auto consider = [&](int candidatePos, int candidateKind) {
            if (candidatePos >= 0 && candidatePos < nextPos) {
                nextPos = candidatePos;
                kind = candidateKind;
            }
        };
        consider(brPos, 0);
        consider(tabPos, 1);
        consider(tPos, 2);
        consider(drawingPos, 3);

        if (kind < 0) {
            break;
        }

        if (kind == 0) {
            text += QLatin1Char('\n');
            pos = paragraphXml.indexOf(QLatin1Char('>'), brPos);
            pos = pos < 0 ? paragraphXml.size() : pos + 1;
            continue;
        }

        if (kind == 1) {
            text += QLatin1Char(' ');
            pos = paragraphXml.indexOf(QLatin1Char('>'), tabPos);
            pos = pos < 0 ? paragraphXml.size() : pos + 1;
            continue;
        }

        if (kind == 2) {
            static const QRegularExpression textPattern(QStringLiteral("<w:t[^>]*>([^<]*)</w:t>"));
            const auto match = textPattern.match(paragraphXml, tPos);
            if (match.hasMatch()) {
                text += decodeXmlEntities(match.captured(1));
                pos = match.capturedEnd(0);
            } else {
                pos = tPos + 4;
            }
            continue;
        }

        hadDrawing = true;
        pos = paragraphXml.indexOf(QLatin1Char('>'), drawingPos);
        pos = pos < 0 ? paragraphXml.size() : pos + 1;
    }

    text = normalizeInlineSpaces(text);
    if (text.isEmpty() && hadDrawing) {
        return QStringLiteral("[图片]");
    }
    return text;
}

QString extractFieldAfterLabel(const QString &xml, const QString &label)
{
    const QRegularExpression pattern(
        QStringLiteral("%1</w:t></w:r>([\\s\\S]*?)(?:</w:tc>|</w:p>)").arg(QRegularExpression::escape(label)));
    const auto match = pattern.match(xml);
    if (!match.hasMatch()) {
        return {};
    }

    const QString fragment = match.captured(1);
    static const QRegularExpression textPattern(QStringLiteral("<w:t[^>]*>([^<]*)</w:t>"));
    QString value;
    auto it = textPattern.globalMatch(fragment);
    while (it.hasNext()) {
        value += it.next().captured(1);
    }
    return value.trimmed();
}

void extractStudentMetaFromHeaderLine(const QString &xml,
                                      QString &className,
                                      QString &studentId,
                                      QString &studentName)
{
    static const QRegularExpression paragraphPattern(QStringLiteral("<w:p[\\s>][\\s\\S]*?</w:p>"));
    QString headerLine;

    auto it = paragraphPattern.globalMatch(xml);
    while (it.hasNext()) {
        const QString paragraphXml = it.next().captured(0);
        QString line = extractParagraphText(paragraphXml);
        line = normalizeSpacedChineseTitle(line);
        line = normalizeInlineSpaces(line);
        if (line.contains(QStringLiteral("班级")) && line.contains(QStringLiteral("学号"))
            && line.contains(QStringLiteral("姓名"))) {
            headerLine = line;
            break;
        }
    }

    if (headerLine.isEmpty()) {
        int experimentLineIndex = -1;
        QStringList paragraphLines;
        it = paragraphPattern.globalMatch(xml);
        while (it.hasNext()) {
            const QString paragraphXml = it.next().captured(0);
            QString line = extractParagraphText(paragraphXml);
            line = normalizeSpacedChineseTitle(normalizeInlineSpaces(line));
            if (!line.isEmpty()) {
                paragraphLines.append(line);
            }
        }
        for (int i = 0; i < paragraphLines.size(); ++i) {
            if (paragraphLines.at(i).contains(QStringLiteral("实验名称"))) {
                experimentLineIndex = i;
                break;
            }
        }
        if (experimentLineIndex >= 0 && experimentLineIndex + 1 < paragraphLines.size()) {
            headerLine = paragraphLines.at(experimentLineIndex + 1);
        }
    }

    if (headerLine.isEmpty()) {
        return;
    }

    static const QRegularExpression classPattern(QStringLiteral("班级：\\s*(.*?)\\s*学号"));
    const auto classMatch = classPattern.match(headerLine);
    if (classMatch.hasMatch()) {
        className = classMatch.captured(1).trimmed();
    }

    static const QRegularExpression digitPattern(QStringLiteral("\\d+"));
    QString longestDigits;
    auto digitIt = digitPattern.globalMatch(headerLine);
    while (digitIt.hasNext()) {
        const QString digits = digitIt.next().captured(0);
        if (digits.length() > longestDigits.length()) {
            longestDigits = digits;
        }
    }
    studentId = longestDigits;

    static const QRegularExpression namePattern(QStringLiteral("姓名：\\s*(.*)$"));
    const auto nameMatch = namePattern.match(headerLine);
    studentName = nameMatch.hasMatch() ? nameMatch.captured(1).trimmed() : QString();
}

QString stripMarkdownText(const QString &text)
{
    QString result = text;
    result.replace(QRegularExpression(QStringLiteral("```[\\s\\S]*?```")), QString());
    result.replace(QRegularExpression(QStringLiteral("\\*\\*([^*\\n]+)\\*\\*")), QStringLiteral("\\1"));
    result.replace(QRegularExpression(QStringLiteral("(?<!\\*)\\*([^*\\n]+)\\*(?!\\*)")), QStringLiteral("\\1"));
    result.replace(QRegularExpression(QStringLiteral("(?m)^#{1,6}\\s*")), QString());
    result.replace(QRegularExpression(QStringLiteral("(?m)^[-*+]\\s+")), QString());
    return result.trimmed();
}

bool isGrayTableRow(const QString &rowXml)
{
    return rowXml.contains(QStringLiteral("w:fill=\"F1F1F1\""), Qt::CaseInsensitive)
        || rowXml.contains(QStringLiteral("w:fill=\"f1f1f1\""));
}

bool isSectionHeadingLine(const QString &line)
{
    const QString trimmed = line.trimmed();
    static const QRegularExpression headingPattern(
        QStringLiteral("^(?:一[、.]?\\s*)?实验步骤$"
                       "|(?:二[、.]?\\s*)?(?:实验的关键点(?:及解决方法)?|关键点(?:及解决方法)?)$"
                       "|(?:三[、.]?\\s*)?(?:实验总结|总结)$"
                       "|附实验过程材料.*$"));
    return headingPattern.match(trimmed).hasMatch();
}

QString extractRunPropertiesFromCell(const QString &cellXml)
{
    static const QRegularExpression rPrPattern(QStringLiteral("<w:rPr>[\\s\\S]*?</w:rPr>"));
    const auto match = rPrPattern.match(cellXml);
    return match.hasMatch() ? match.captured(0) : QString();
}

QString extractBodyIndentPPr(const QString &cellXml)
{
    static const QRegularExpression indentPattern(
        QStringLiteral("<w:pPr>\\s*<w:ind[^>]*/>\\s*</w:pPr>"));
    const auto match = indentPattern.match(cellXml);
    if (match.hasMatch()) {
        return match.captured(0);
    }
    return QStringLiteral("<w:pPr><w:ind w:firstLineChars=\"200\" w:firstLine=\"480\"/></w:pPr>");
}

QString makeTextRunXml(const QString &text, const QString &fontFamily, int fontSizePt);

QString makeRunWithTemplate(const QString &text, const QString &rPrTemplate, const ReportFontStyle &style)
{
    if (!rPrTemplate.isEmpty()) {
        return QStringLiteral("<w:r>%1<w:t xml:space=\"preserve\">%2</w:t></w:r>")
            .arg(rPrTemplate, escapeXml(text));
    }
    return makeTextRunXml(text, style.family, style.sizePt);
}

QString makeParagraphXml(const QString &text, const QString &fontFamily, int fontSizePt, bool indentFirstLine);
QString buildParagraphsFromCellTemplate(const QString &cellXml,
                                        const QString &content,
                                        const ReportFontStyle &style);
bool extractTableCellPrefix(const QString &cellXml, QString &cellPrefix);
bool findSectionContentRowRange(const QString &xml,
                                const QString &sectionLabel,
                                int &rowStart,
                                int &rowEnd,
                                QString &cellPrefix);

bool replaceTableRowContent(QString &xml,
                            int rowStart,
                            int rowEnd,
                            const QString &content,
                            const ReportFontStyle &style)
{
    const QString rowXml = xml.mid(rowStart, rowEnd - rowStart);
    static const QRegularExpression cellPattern(QStringLiteral("<w:tc[\\s>][\\s\\S]*?</w:tc>"));
    QRegularExpressionMatch lastCellMatch;
    auto cellIt = cellPattern.globalMatch(rowXml);
    while (cellIt.hasNext()) {
        lastCellMatch = cellIt.next();
    }
    if (!lastCellMatch.hasMatch()) {
        return false;
    }

    const QString cellXml = lastCellMatch.captured(0);
    QString cellPrefix;
    if (!extractTableCellPrefix(cellXml, cellPrefix)) {
        return false;
    }

    const QString newCell = cellPrefix + buildParagraphsFromCellTemplate(cellXml, content, style)
                            + QStringLiteral("</w:tc>");
    const int cellStartInRow = lastCellMatch.capturedStart(0);
    const int cellEndInRow = lastCellMatch.capturedEnd(0);
    const QString newRow = rowXml.left(cellStartInRow) + newCell + rowXml.mid(cellEndInRow);
    xml = xml.left(rowStart) + newRow + xml.mid(rowEnd);
    return true;
}

QString rowLeadingText(const QString &rowXml)
{
    static const QRegularExpression cellPattern(QStringLiteral("<w:tc[\\s>][\\s\\S]*?</w:tc>"));
    QRegularExpressionMatch lastCellMatch;
    auto cellIt = cellPattern.globalMatch(rowXml);
    while (cellIt.hasNext()) {
        lastCellMatch = cellIt.next();
    }
    if (!lastCellMatch.hasMatch()) {
        return {};
    }

    static const QRegularExpression paragraphPattern(QStringLiteral("<w:p[\\s>][\\s\\S]*?</w:p>"));
    auto paraIt = paragraphPattern.globalMatch(lastCellMatch.captured(0));
    while (paraIt.hasNext()) {
        const QString line = extractParagraphText(paraIt.next().captured(0));
        if (!line.isEmpty() && line != QStringLiteral("[图片]")) {
            return normalizeInlineSpaces(normalizeSpacedChineseTitle(line));
        }
    }
    return {};
}

bool findBodyContentRowRanges(const QString &xml, QList<QPair<int, int>> &rowRanges)
{
    static const QRegularExpression rowPattern(QStringLiteral("<w:tr[\\s>][\\s\\S]*?</w:tr>"));
    QList<QRegularExpressionMatch> rows;
    auto rowIt = rowPattern.globalMatch(xml);
    while (rowIt.hasNext()) {
        rows.append(rowIt.next());
    }

    int bodyHeaderIndex = -1;
    int gradeRowIndex = rows.size();
    for (int i = 0; i < rows.size(); ++i) {
        const QString rowXml = rows.at(i).captured(0);
        if (bodyHeaderIndex < 0 && rowXml.contains(QStringLiteral("教学实验报告正文"))
            && (rowXml.contains(QStringLiteral("F1F1F1")) || rowXml.contains(QStringLiteral("f1f1f1")))) {
            bodyHeaderIndex = i;
        }
        if (rowXml.contains(QStringLiteral("实验（践）成绩")) || rowXml.contains(QStringLiteral("实验(践)成绩"))) {
            gradeRowIndex = i;
            break;
        }
    }

    if (bodyHeaderIndex < 0 || bodyHeaderIndex + 1 >= gradeRowIndex) {
        return false;
    }

    int stepIdx = -1;
    int keyIdx = -1;
    int sumIdx = -1;
    for (int i = bodyHeaderIndex + 1; i < gradeRowIndex; ++i) {
        const QString lead = rowLeadingText(rows.at(i).captured(0));
        if (lead.startsWith(QStringLiteral("二、"))
            || lead.contains(QStringLiteral("实验的关键点及解决方法"))
            || lead.contains(QStringLiteral("实验的关键点"))) {
            if (keyIdx < 0) {
                keyIdx = i;
            }
        } else if (lead.startsWith(QStringLiteral("三、")) || lead.contains(QStringLiteral("实验总结"))) {
            if (sumIdx < 0) {
                sumIdx = i;
            }
        } else if (lead.startsWith(QStringLiteral("实验步骤")) || lead == QStringLiteral("实验步骤")) {
            if (stepIdx < 0) {
                stepIdx = i;
            }
        }
    }

    if (keyIdx >= 0 && sumIdx > keyIdx) {
        if (stepIdx < 0 || stepIdx >= keyIdx) {
            stepIdx = bodyHeaderIndex + 1;
        }
        rowRanges.append({rows.at(stepIdx).capturedStart(0), rows.at(stepIdx).capturedEnd(0)});
        rowRanges.append({rows.at(keyIdx).capturedStart(0), rows.at(keyIdx).capturedEnd(0)});
        rowRanges.append({rows.at(sumIdx).capturedStart(0), rows.at(sumIdx).capturedEnd(0)});
        return true;
    }

    const int contentRowCount = gradeRowIndex - bodyHeaderIndex - 1;
    if (contentRowCount == 3) {
        for (int i = bodyHeaderIndex + 1; i < gradeRowIndex; ++i) {
            rowRanges.append({rows.at(i).capturedStart(0), rows.at(i).capturedEnd(0)});
        }
        return true;
    }

    if (contentRowCount > 3 && stepIdx >= 0) {
        rowRanges.append({rows.at(stepIdx).capturedStart(0), rows.at(stepIdx).capturedEnd(0)});
        if (keyIdx >= 0) {
            rowRanges.append({rows.at(keyIdx).capturedStart(0), rows.at(keyIdx).capturedEnd(0)});
        }
        if (sumIdx >= 0) {
            rowRanges.append({rows.at(sumIdx).capturedStart(0), rows.at(sumIdx).capturedEnd(0)});
        }
        return !rowRanges.isEmpty();
    }

    for (int i = bodyHeaderIndex + 1; i < gradeRowIndex; ++i) {
        rowRanges.append({rows.at(i).capturedStart(0), rows.at(i).capturedEnd(0)});
    }
    return !rowRanges.isEmpty();
}

QStringList splitReportBodyContent(const QString &content)
{
    QString text = stripMarkdownText(content.trimmed());
    QStringList parts(3);

    static const QRegularExpression keyMarker(
        QStringLiteral("(?:^|\\n)\\s*(?:二[、.]?\\s*)?(?:实验的关键点(?:及解决方法)?|关键点(?:及解决方法)?)"));
    static const QRegularExpression sumMarker(
        QStringLiteral("(?:^|\\n)\\s*(?:三[、.]?\\s*)?实验总结"));

    int keyIdx = -1;
    int sumIdx = -1;
    const auto keyMatch = keyMarker.match(text);
    if (keyMatch.hasMatch()) {
        keyIdx = keyMatch.capturedStart(0);
    }
    const auto sumMatch = sumMarker.match(text);
    if (sumMatch.hasMatch()) {
        sumIdx = sumMatch.capturedStart(0);
    }

    if (keyIdx >= 0 && sumIdx > keyIdx) {
        parts[0] = text.left(keyIdx).trimmed();
        parts[1] = text.mid(keyIdx, sumIdx - keyIdx).trimmed();
        parts[2] = text.mid(sumIdx).trimmed();
    } else if (keyIdx >= 0) {
        parts[0] = text.left(keyIdx).trimmed();
        parts[1] = text.mid(keyIdx).trimmed();
    } else if (sumIdx >= 0) {
        parts[0] = text.left(sumIdx).trimmed();
        parts[2] = text.mid(sumIdx).trimmed();
    } else {
        parts[0] = text;
    }

    static const QStringList canonicalTitles = {
        QStringLiteral("实验步骤"),
        QStringLiteral("二、实验的关键点及解决方法"),
        QStringLiteral("三、实验总结"),
    };

    for (int i = 0; i < parts.size(); ++i) {
        if (parts.at(i).isEmpty()) {
            continue;
        }
        const QString title = canonicalTitles.at(i);
        const QString normalizedPart = stripMarkdownText(parts.at(i));
        if (!normalizedPart.contains(title) && !normalizedPart.contains(title.mid(2))) {
            parts[i] = title + QStringLiteral("\n") + normalizedPart;
        } else {
            parts[i] = normalizedPart;
        }
    }

    if (!parts.at(2).isEmpty()) {
        static const QRegularExpression attachPattern(QStringLiteral("(附实验过程材料[^\\n]*)"));
        const auto attachMatch = attachPattern.match(parts.at(2));
        if (attachMatch.hasMatch()) {
            const int endPos = attachMatch.capturedEnd(1);
            const QString afterAttach = parts.at(2).mid(endPos).trimmed();
            if (afterAttach.contains(QStringLiteral("#include")) || afterAttach.contains(QStringLiteral("int main"))
                || afterAttach.contains(QStringLiteral("void ")) || afterAttach.contains(QStringLiteral("printf"))) {
                parts[2] = parts.at(2).left(endPos).trimmed();
            }
        } else if (!parts.at(2).contains(QStringLiteral("附实验过程材料"))) {
            parts[2] += QStringLiteral("\n附实验过程材料");
        }
    }

    return parts;
}

bool writeReportBodyInXml(QString &xml, const QString &content, const ReportFontStyle &style)
{
    QList<QPair<int, int>> rowRanges;
    if (!findBodyContentRowRanges(xml, rowRanges)) {
        int rowStart = 0;
        int rowEnd = 0;
        QString cellPrefix;
        if (!findSectionContentRowRange(xml, QStringLiteral("教学实验报告正文"), rowStart, rowEnd, cellPrefix)) {
            return false;
        }
        return replaceTableRowContent(xml, rowStart, rowEnd, content, style);
    }

    const QString cleaned = stripMarkdownText(content);
    const QStringList parts = splitReportBodyContent(cleaned);
    const int rowCount = rowRanges.size();
    const bool splitOk = !parts.at(1).trimmed().isEmpty() || !parts.at(2).trimmed().isEmpty();

    if (rowCount == 1 || !splitOk) {
        return replaceTableRowContent(xml, rowRanges.at(0).first, rowRanges.at(0).second, cleaned, style);
    }

    for (int i = rowCount - 1; i >= 0; --i) {
        if (i >= parts.size() || parts.at(i).trimmed().isEmpty()) {
            continue;
        }
        if (!replaceTableRowContent(xml, rowRanges.at(i).first, rowRanges.at(i).second, parts.at(i), style)) {
            return false;
        }
    }

    return true;
}

bool writeBodyPartInXml(QString &xml, int partIndex, const QString &content, const ReportFontStyle &style)
{
    QList<QPair<int, int>> rowRanges;
    if (!findBodyContentRowRanges(xml, rowRanges)) {
        return false;
    }
    if (partIndex < 0 || partIndex >= rowRanges.size()) {
        return false;
    }

    QString partContent = stripMarkdownText(content.trimmed());
    const QString title = ReportSections::bodyPartTitle(partIndex);
    if (!title.isEmpty() && !partContent.contains(title)) {
        partContent = title + QStringLiteral("\n") + partContent;
    }
    if (partIndex == 2 && !partContent.contains(QStringLiteral("附实验过程材料"))) {
        partContent += QStringLiteral("\n附实验过程材料");
    }

    return replaceTableRowContent(xml,
                                  rowRanges.at(partIndex).first,
                                  rowRanges.at(partIndex).second,
                                  partContent,
                                  style);
}

bool replaceStudentInfoParagraph(QString &xml,
                                 const QString &className,
                                 const QString &studentId,
                                 const QString &studentName,
                                 const ReportFontStyle &style)
{
    static const QRegularExpression paragraphPattern(QStringLiteral("<w:p[\\s>][\\s\\S]*?</w:p>"));
    auto it = paragraphPattern.globalMatch(xml);
    while (it.hasNext()) {
        const auto match = it.next();
        const QString paragraphXml = match.captured(0);
        const QString plain = extractParagraphText(paragraphXml);
        if (!plain.contains(QStringLiteral("班级")) || !plain.contains(QStringLiteral("学号"))
            || !plain.contains(QStringLiteral("姓名"))) {
            continue;
        }

        static const QRegularExpression pPrPattern(
            QStringLiteral("^(<w:p[^>]*>\\s*<w:pPr>[\\s\\S]*?</w:pPr>)"));
        QString pOpen;
        const auto pPrMatch = pPrPattern.match(paragraphXml);
        if (pPrMatch.hasMatch()) {
            pOpen = pPrMatch.captured(1);
        } else {
            static const QRegularExpression pOpenPattern(QStringLiteral("^(<w:p[^>]*>)"));
            const auto openMatch = pOpenPattern.match(paragraphXml);
            pOpen = openMatch.hasMatch() ? openMatch.captured(1) : QStringLiteral("<w:p>");
        }

        const QString text = QStringLiteral("班级：  %1  学号：  %2  姓名：  %3")
                                 .arg(className.trimmed(), studentId.trimmed(), studentName.trimmed());
        const QString rPr = extractRunPropertiesFromCell(paragraphXml);
        const QString runXml = makeRunWithTemplate(text, rPr, style);
        const QString newParagraph = pOpen + runXml + QStringLiteral("</w:p>");
        xml = xml.left(match.capturedStart(0)) + newParagraph + xml.mid(match.capturedEnd(0));
        return true;
    }

    return false;
}

QString makeTextRunXml(const QString &text, const QString &fontFamily, int fontSizePt)
{
    const QString family = fontFamily.trimmed().isEmpty() ? QStringLiteral("宋体") : fontFamily.trimmed();
    const int clampedSizePt = qBound(6, fontSizePt, 72);
    const int sizeHalfPt = clampedSizePt * 2;
    return QStringLiteral(
               "<w:r><w:rPr><w:rFonts w:ascii=\"%2\" w:hAnsi=\"%2\" w:eastAsia=\"%2\" w:cs=\"%2\"/>"
               "<w:sz w:val=\"%3\"/><w:szCs w:val=\"%3\"/></w:rPr>"
               "<w:t xml:space=\"preserve\">%1</w:t></w:r>")
        .arg(escapeXml(text), escapeXml(family), QString::number(sizeHalfPt));
}

QString makeParagraphXml(const QString &text, const QString &fontFamily, int fontSizePt, bool indentFirstLine)
{
    if (indentFirstLine) {
        return QStringLiteral(
                   "<w:p><w:pPr><w:ind w:firstLineChars=\"200\" w:firstLine=\"480\"/></w:pPr>%1</w:p>")
            .arg(makeTextRunXml(text, fontFamily, fontSizePt));
    }
    return QStringLiteral("<w:p>%1</w:p>").arg(makeTextRunXml(text, fontFamily, fontSizePt));
}

QString buildParagraphsFromCellTemplate(const QString &cellXml,
                                        const QString &content,
                                        const ReportFontStyle &style)
{
    const QString rPr = extractRunPropertiesFromCell(cellXml);
    const QString indentPPr = extractBodyIndentPPr(cellXml);
    const QString cleaned = stripMarkdownText(content);
    const QStringList paragraphs = cleaned.split(QRegularExpression(QStringLiteral("\\n+")), Qt::SkipEmptyParts);

    if (paragraphs.isEmpty()) {
        return QStringLiteral("<w:p>%1</w:p>")
            .arg(makeRunWithTemplate(QStringLiteral(" "), rPr, style));
    }

    QString xml;
    for (const QString &paragraph : paragraphs) {
        const QString trimmed = paragraph.trimmed();
        const QString pPr = isSectionHeadingLine(trimmed) ? QString() : indentPPr;
        xml += QStringLiteral("<w:p>%1%2</w:p>")
                   .arg(pPr, makeRunWithTemplate(trimmed, rPr, style));
    }
    return xml;
}

bool extractTableCellPrefix(const QString &cellXml, QString &cellPrefix)
{
    static const QRegularExpression tcPrPattern(
        QStringLiteral("^(<w:tc[^>]*>)(\\s*<w:tcPr>[\\s\\S]*?</w:tcPr>)"));
    const auto tcPrMatch = tcPrPattern.match(cellXml);
    if (tcPrMatch.hasMatch()) {
        cellPrefix = tcPrMatch.captured(1) + tcPrMatch.captured(2);
        return true;
    }

    static const QRegularExpression tcOpenPattern(QStringLiteral("^(<w:tc[^>]*>)"));
    const auto tcOpenMatch = tcOpenPattern.match(cellXml);
    if (tcOpenMatch.hasMatch()) {
        cellPrefix = tcOpenMatch.captured(1);
        return true;
    }

    cellPrefix = QStringLiteral("<w:tc>");
    return false;
}

QString extractTextFromCellXml(const QString &cellXml)
{
    static const QRegularExpression paragraphPattern(QStringLiteral("<w:p[\\s>][\\s\\S]*?</w:p>"));
    QStringList lines;
    auto it = paragraphPattern.globalMatch(cellXml);
    while (it.hasNext()) {
        const QString line = extractParagraphText(it.next().captured(0));
        if (!line.isEmpty() && line != QStringLiteral("[图片]")) {
            lines.append(line);
        }
    }
    return lines.join(QStringLiteral("\n"));
}

bool findSectionContentRowRange(const QString &xml,
                                const QString &sectionLabel,
                                int &rowStart,
                                int &rowEnd,
                                QString &cellPrefix)
{
    static const QRegularExpression rowPattern(QStringLiteral("<w:tr[\\s>][\\s\\S]*?</w:tr>"));
    QList<QRegularExpressionMatch> rows;
    auto rowIt = rowPattern.globalMatch(xml);
    while (rowIt.hasNext()) {
        rows.append(rowIt.next());
    }

    for (int i = 0; i < rows.size(); ++i) {
        const QString rowXml = rows.at(i).captured(0);
        if (!rowXml.contains(sectionLabel) || !isGrayTableRow(rowXml)) {
            continue;
        }

        if (i + 1 >= rows.size()) {
            return false;
        }

        const QString contentRowXml = rows.at(i + 1).captured(0);
        rowStart = rows.at(i + 1).capturedStart(0);
        rowEnd = rows.at(i + 1).capturedEnd(0);

        static const QRegularExpression cellPattern(QStringLiteral("<w:tc[\\s>][\\s\\S]*?</w:tc>"));
        QRegularExpressionMatch lastCellMatch;
        auto cellIt = cellPattern.globalMatch(contentRowXml);
        while (cellIt.hasNext()) {
            lastCellMatch = cellIt.next();
        }
        if (!lastCellMatch.hasMatch()) {
            return false;
        }

        return extractTableCellPrefix(lastCellMatch.captured(0), cellPrefix);
    }

    return false;
}

QString extractSectionFromPreview(const QString &previewText, const QString &sectionLabel)
{
    const QString marker = ReportSections::markerForLabel(sectionLabel);
    const QStringList lines = previewText.split(QLatin1Char('\n'));
    QStringList collected;
    bool capturing = false;

    for (const QString &rawLine : lines) {
        const QString line = rawLine.trimmed();
        if (line.isEmpty()) {
            continue;
        }

        if (line == marker || line == sectionLabel) {
            capturing = true;
            continue;
        }

        if (capturing) {
            if (line.startsWith(QStringLiteral("【")) && line.endsWith(QStringLiteral("】"))) {
                break;
            }
            if (line == QStringLiteral("实验目标") || line == QStringLiteral("实验环境")
                || line == QStringLiteral("实验内容") || line == QStringLiteral("教学实验报告正文")
                || line == QStringLiteral("分析总结")) {
                break;
            }
            collected.append(line);
        }
    }

    return collected.join(QStringLiteral("\n")).trimmed();
}

bool writeSectionInXml(QString &xml,
                       const QString &sectionLabel,
                       const QString &content,
                       const ReportFontStyle &style)
{
    if (sectionLabel == QStringLiteral("教学实验报告正文")) {
        return writeReportBodyInXml(xml, content, style);
    }

    int rowStart = 0;
    int rowEnd = 0;
    QString cellPrefix;
    if (!findSectionContentRowRange(xml, sectionLabel, rowStart, rowEnd, cellPrefix)) {
        return false;
    }

    const QString rowXml = xml.mid(rowStart, rowEnd - rowStart);
    static const QRegularExpression cellPattern(QStringLiteral("<w:tc[\\s>][\\s\\S]*?</w:tc>"));
    QRegularExpressionMatch lastCellMatch;
    auto cellIt = cellPattern.globalMatch(rowXml);
    while (cellIt.hasNext()) {
        lastCellMatch = cellIt.next();
    }
    if (!lastCellMatch.hasMatch()) {
        return false;
    }

    const QString cellXml = lastCellMatch.captured(0);
    const QString newCell = cellPrefix + buildParagraphsFromCellTemplate(cellXml, content, style)
                            + QStringLiteral("</w:tc>");
    const int cellStartInRow = lastCellMatch.capturedStart(0);
    const int cellEndInRow = lastCellMatch.capturedEnd(0);

    const QString newRow = rowXml.left(cellStartInRow) + newCell + rowXml.mid(cellEndInRow);
    xml = xml.left(rowStart) + newRow + xml.mid(rowEnd);
    return true;
}

QString formatPreviewText(const QString &xml)
{
    static const QRegularExpression paragraphPattern(QStringLiteral("<w:p[\\s>][\\s\\S]*?</w:p>"));
    QString result;
    QString previousLine;

    auto it = paragraphPattern.globalMatch(xml);
    while (it.hasNext()) {
        const QString paragraphXml = it.next().captured(0);
        QString line = extractParagraphText(paragraphXml);
        if (line == QStringLiteral("[图片]")) {
            if (!result.isEmpty() && !result.endsWith(QLatin1Char('\n'))) {
                result += QLatin1Char('\n');
            }
            result += line + QLatin1Char('\n');
            previousLine = line;
            continue;
        }

        line = normalizeSpacedChineseTitle(line);
        line = normalizeInlineSpaces(line);
        if (line.isEmpty()) {
            continue;
        }

        static const QStringList sectionHeaders = {
            QStringLiteral("实验目标"), QStringLiteral("实验环境"), QStringLiteral("实验内容"),
            QStringLiteral("教学实验报告正文"), QStringLiteral("分析总结"),
        };

        bool addBlankBefore = false;
        if (sectionHeaders.contains(line) || paragraphXml.contains(QStringLiteral("w:fill=\"F1F1F1\""))) {
            addBlankBefore = !result.isEmpty();
            line = QStringLiteral("【%1】").arg(line);
        }

        if (addBlankBefore && !result.endsWith(QStringLiteral("\n\n"))) {
            if (!result.endsWith(QLatin1Char('\n'))) {
                result += QLatin1Char('\n');
            }
            result += QLatin1Char('\n');
        } else if (!result.isEmpty() && !result.endsWith(QLatin1Char('\n'))) {
            result += QLatin1Char('\n');
        }

        result += line + QLatin1Char('\n');
        previousLine = line;
    }

    result.replace(QRegularExpression(QStringLiteral("\n{3,}")), QStringLiteral("\n\n"));
    return result.trimmed();
}

QString extractSectionFromXml(const QString &xml, const QString &sectionLabel)
{
    int rowStart = 0;
    int rowEnd = 0;
    QString cellPrefix;
    if (!findSectionContentRowRange(xml, sectionLabel, rowStart, rowEnd, cellPrefix)) {
        return {};
    }

    const QString rowXml = xml.mid(rowStart, rowEnd - rowStart);
    static const QRegularExpression cellPattern(QStringLiteral("<w:tc[\\s>][\\s\\S]*?</w:tc>"));
    QRegularExpressionMatch lastCellMatch;
    auto cellIt = cellPattern.globalMatch(rowXml);
    while (cellIt.hasNext()) {
        lastCellMatch = cellIt.next();
    }
    if (!lastCellMatch.hasMatch()) {
        return {};
    }

    return extractTextFromCellXml(lastCellMatch.captured(0)).trimmed();
}

QString extractExistingBodySummary(const QString &previewText)
{
    const QString body = extractSectionFromPreview(previewText, QStringLiteral("教学实验报告正文"));
    if (body.trimmed().length() < 30) {
        return {};
    }

    static const QStringList placeholderHints = {
        QStringLiteral("实验步骤"),
        QStringLiteral("二、实验的关键点及解决方法"),
        QStringLiteral("三、实验总结"),
        QStringLiteral("附实验过程材料"),
    };

    QString compact = body;
    compact.remove(QRegularExpression(QStringLiteral("\\s+")));
    for (const QString &hint : placeholderHints) {
        QString h = hint;
        h.remove(QRegularExpression(QStringLiteral("\\s+")));
        compact.remove(h);
    }

    return compact.trimmed().length() >= 20 ? body.trimmed() : QString();
}

} // namespace

bool DocxHandler::readReportInfo(const QString &filePath, DocxReportInfo &info, QString &error)
{
    const QString xml = readDocumentXml(filePath, error);
    if (xml.isEmpty()) {
        return false;
    }

    info.studentName = extractFieldAfterLabel(xml, QStringLiteral("姓名："));
    info.studentId = extractFieldAfterLabel(xml, QStringLiteral("学号："));
    info.className = extractFieldAfterLabel(xml, QStringLiteral("班    级："));
    if (info.className.isEmpty()) {
        info.className = extractFieldAfterLabel(xml, QStringLiteral("班级："));
    }
    info.experimentName = extractFieldAfterLabel(xml, QStringLiteral("实验名称："));
    info.experimentDate = extractFieldAfterLabel(xml, QStringLiteral("日期："));
    info.teacherName = extractFieldAfterLabel(xml, QStringLiteral("指导教师："));
    if (info.teacherName.isEmpty()) {
        info.teacherName = extractFieldAfterLabel(xml, QStringLiteral("指导老师："));
    }
    info.experimentGoal = extractSectionFromXml(xml, QStringLiteral("实验目标"));
    info.experimentEnvironment = extractSectionFromXml(xml, QStringLiteral("实验环境"));
    info.experimentContent = extractSectionFromXml(xml, QStringLiteral("实验内容"));
    info.previewText = formatPreviewText(xml);
    extractStudentMetaFromHeaderLine(xml, info.className, info.studentId, info.studentName);
    return true;
}

QVector<DocxPreviewImage> DocxHandler::extractPreviewImages(const QString &filePath, QString &error)
{
    QVector<DocxPreviewImage> images;
    error.clear();

    if (!isZipFile(filePath)) {
        error = QStringLiteral("该文件不是有效的 docx（ZIP）文档");
        return images;
    }

    const QByteArray srcPath = QDir::toNativeSeparators(QFileInfo(filePath).absoluteFilePath()).toUtf8();
    mz_zip_archive reader{};
    if (!mz_zip_reader_init_file(&reader, srcPath.constData(), 0)) {
        error = QStringLiteral("无法打开 docx（ZIP 读取失败）");
        return images;
    }

    const mz_uint numFiles = mz_zip_reader_get_num_files(&reader);
    for (mz_uint i = 0; i < numFiles; ++i) {
        mz_zip_archive_file_stat stat{};
        if (!mz_zip_reader_file_stat(&reader, i, &stat)) {
            continue;
        }

        const QString normalized = normalizeZipEntry(QString::fromUtf8(stat.m_filename));
        if (!normalized.startsWith(QStringLiteral("word/media/"), Qt::CaseInsensitive)) {
            continue;
        }

        size_t size = 0;
        void *buffer = mz_zip_reader_extract_to_heap(&reader, i, &size, 0);
        if (!buffer || size == 0) {
            mz_free(buffer);
            continue;
        }

        DocxPreviewImage image;
        image.name = QFileInfo(normalized).fileName();
        image.data = QByteArray(static_cast<const char *>(buffer), static_cast<int>(size));
        mz_free(buffer);
        images.push_back(image);
    }

    mz_zip_reader_end(&reader);
    return images;
}

QString DocxHandler::extractSectionContent(const QString &filePath, const QString &sectionLabel, QString &error)
{
    const QString xml = readDocumentXml(filePath, error);
    if (xml.isEmpty()) {
        return {};
    }

    if (sectionLabel == QStringLiteral("教学实验报告正文")) {
        QList<QPair<int, int>> rowRanges;
        if (findBodyContentRowRanges(xml, rowRanges)) {
            QStringList chunks;
            for (const QPair<int, int> &range : rowRanges) {
                const QString rowXml = xml.mid(range.first, range.second - range.first);
                static const QRegularExpression cellPattern(QStringLiteral("<w:tc[\\s>][\\s\\S]*?</w:tc>"));
                QRegularExpressionMatch lastCellMatch;
                auto cellIt = cellPattern.globalMatch(rowXml);
                while (cellIt.hasNext()) {
                    lastCellMatch = cellIt.next();
                }
                if (lastCellMatch.hasMatch()) {
                    const QString text = extractTextFromCellXml(lastCellMatch.captured(0));
                    if (!text.trimmed().isEmpty()) {
                        chunks.append(text);
                    }
                }
            }
            if (!chunks.isEmpty()) {
                return chunks.join(QStringLiteral("\n\n"));
            }
        }
    }

    int rowStart = 0;
    int rowEnd = 0;
    QString cellPrefix;
    if (findSectionContentRowRange(xml, sectionLabel, rowStart, rowEnd, cellPrefix)) {
        const QString rowXml = xml.mid(rowStart, rowEnd - rowStart);
        static const QRegularExpression cellPattern(QStringLiteral("<w:tc[\\s>][\\s\\S]*?</w:tc>"));
        QRegularExpressionMatch lastCellMatch;
        auto cellIt = cellPattern.globalMatch(rowXml);
        while (cellIt.hasNext()) {
            lastCellMatch = cellIt.next();
        }
        if (lastCellMatch.hasMatch()) {
            return extractTextFromCellXml(lastCellMatch.captured(0));
        }
    }

    DocxReportInfo info;
    if (readReportInfo(filePath, info, error)) {
        error.clear();
        return extractSectionFromPreview(info.previewText, sectionLabel);
    }

    return {};
}

QString DocxHandler::extractBodyPartContent(const QString &filePath, int partIndex, QString &error)
{
    QString xml = readDocumentXml(filePath, error);
    if (xml.isEmpty()) {
        return {};
    }

    QList<QPair<int, int>> rowRanges;
    if (!findBodyContentRowRanges(xml, rowRanges)) {
        error = QStringLiteral("未在文档中找到正文栏目");
        return {};
    }
    if (partIndex < 0 || partIndex >= rowRanges.size()) {
        error = QStringLiteral("正文分节索引无效");
        return {};
    }

    const QString rowXml = xml.mid(rowRanges.at(partIndex).first,
                                   rowRanges.at(partIndex).second - rowRanges.at(partIndex).first);
    static const QRegularExpression cellPattern(QStringLiteral("<w:tc[\\s>][\\s\\S]*?</w:tc>"));
    QRegularExpressionMatch lastCellMatch;
    auto cellIt = cellPattern.globalMatch(rowXml);
    while (cellIt.hasNext()) {
        lastCellMatch = cellIt.next();
    }
    if (!lastCellMatch.hasMatch()) {
        return {};
    }

    error.clear();
    return extractTextFromCellXml(lastCellMatch.captured(0));
}

bool DocxHandler::writeSectionContent(const QString &filePath,
                                      const QString &sectionLabel,
                                      const QString &content,
                                      QString &error,
                                      const ReportFontStyle &style)
{
    QString xml = readDocumentXml(filePath, error);
    if (xml.isEmpty()) {
        return false;
    }

    if (!writeSectionInXml(xml, sectionLabel, content, style)) {
        error = QStringLiteral("未在文档中找到「%1」栏目，请确认使用的是标准实验报告模板").arg(sectionLabel);
        return false;
    }

    return replaceDocumentXml(filePath, xml, error);
}

bool DocxHandler::writeBodyPartContent(const QString &filePath,
                                       int partIndex,
                                       const QString &content,
                                       QString &error,
                                       const ReportFontStyle &style)
{
    QString xml = readDocumentXml(filePath, error);
    if (xml.isEmpty()) {
        return false;
    }

    if (!writeBodyPartInXml(xml, partIndex, content, style)) {
        error = QStringLiteral("未在文档中找到正文第 %1 节，请确认使用的是标准实验报告模板")
                    .arg(partIndex + 1);
        return false;
    }

    return replaceDocumentXml(filePath, xml, error);
}

QString DocxHandler::buildAutoPromptFromReport(const DocxReportInfo &info)
{
    QStringList promptLines;
    promptLines << QStringLiteral("请根据以下实验信息，协助撰写/完善数据结构实验报告。");
    promptLines << QString();

    if (!info.experimentName.trimmed().isEmpty()) {
        promptLines << QStringLiteral("【实验名称】");
        promptLines << info.experimentName.trimmed();
        promptLines << QString();
    }

    if (!info.experimentGoal.trimmed().isEmpty()) {
        promptLines << QStringLiteral("【实验目标】");
        promptLines << info.experimentGoal.trimmed();
        promptLines << QString();
    }

    if (!info.experimentEnvironment.trimmed().isEmpty()) {
        promptLines << QStringLiteral("【实验环境】");
        promptLines << info.experimentEnvironment.trimmed();
        promptLines << QString();
    }

    if (!info.experimentContent.trimmed().isEmpty()) {
        promptLines << QStringLiteral("【实验内容 / 题目要求】");
        promptLines << info.experimentContent.trimmed();
        promptLines << QString();
    }

    if (!info.studentName.trimmed().isEmpty() || !info.studentId.trimmed().isEmpty()
        || !info.className.trimmed().isEmpty()) {
        promptLines << QStringLiteral("【学生信息】");
        if (!info.className.trimmed().isEmpty()) {
            promptLines << QStringLiteral("班级：%1").arg(info.className.trimmed());
        }
        if (!info.studentId.trimmed().isEmpty()) {
            promptLines << QStringLiteral("学号：%1").arg(info.studentId.trimmed());
        }
        if (!info.studentName.trimmed().isEmpty()) {
            promptLines << QStringLiteral("姓名：%1").arg(info.studentName.trimmed());
        }
        promptLines << QString();
    }

    promptLines << QStringLiteral("【撰写说明】");
    promptLines << QStringLiteral("· 文档中的实验目标、实验环境、实验内容/要求已给出，请勿生成或修改这三项");
    promptLines << QStringLiteral("· 只需根据上述信息撰写：实验步骤、关键点及解决方法、实验总结");
    promptLines << QStringLiteral("· 禁止 markdown，输出纯文本");

    const QString existingBody = extractExistingBodySummary(info.previewText);
    if (!existingBody.isEmpty()) {
        promptLines << QString();
        promptLines << QStringLiteral("【报告正文已有内容（可参考或完善）】");
        QString snippet = existingBody;
        if (snippet.length() > 2000) {
            snippet = snippet.left(2000) + QStringLiteral("\n……（已截断）");
        }
        promptLines << snippet;
    }

    const bool hasCoreRequirements = !info.experimentGoal.trimmed().isEmpty()
        || !info.experimentEnvironment.trimmed().isEmpty()
        || !info.experimentContent.trimmed().isEmpty();

    if (!hasCoreRequirements && !info.previewText.trimmed().isEmpty()) {
        promptLines << QString();
        promptLines << QStringLiteral("【报告摘要】");
        QString snippet = info.previewText.trimmed();
        if (snippet.length() > 2500) {
            snippet = snippet.left(2500) + QStringLiteral("\n……（已截断）");
        }
        promptLines << snippet;
    }

    return promptLines.join(QStringLiteral("\n"));
}

bool DocxHandler::writeStudentInfo(const QString &filePath,
                                   const QString &className,
                                   const QString &studentId,
                                   const QString &studentName,
                                   QString &error,
                                   const ReportFontStyle &style)
{
    if (className.trimmed().isEmpty() && studentId.trimmed().isEmpty() && studentName.trimmed().isEmpty()) {
        return true;
    }

    QString xml = readDocumentXml(filePath, error);
    if (xml.isEmpty()) {
        return false;
    }

    if (!replaceStudentInfoParagraph(xml, className, studentId, studentName, style)) {
        error = QStringLiteral("未在文档中找到班级/学号/姓名栏，请确认使用的是数据结构实验报告模板");
        return false;
    }

    return replaceDocumentXml(filePath, xml, error);
}
