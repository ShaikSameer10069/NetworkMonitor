#include "xlsxwriter.h"

#include <QFile>
#include <QDateTime>
#include <QRegularExpression>
#include <QtGlobal>

// ---------------------------------------------------------------------
// Cell factories
// ---------------------------------------------------------------------

XlsxWriter::Cell XlsxWriter::Cell::text_(const QString &t, CellStyle s)
{
    Cell c;
    c.empty = false;
    c.isNumber = false;
    c.text = t;
    c.style = s;
    return c;
}

XlsxWriter::Cell XlsxWriter::Cell::num(double n, CellStyle s)
{
    Cell c;
    c.empty = false;
    c.isNumber = true;
    c.number = n;
    c.style = s;
    return c;
}

XlsxWriter::Cell XlsxWriter::Cell::integer(int n, CellStyle s)
{
    Cell c;
    c.empty = false;
    c.isNumber = true;
    c.number = double(n);
    c.style = s;
    return c;
}

XlsxWriter::Cell XlsxWriter::Cell::empty_()
{
    return Cell();
}

// ---------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------

XlsxWriter::XlsxWriter()
{
    Sheet initial;
    initial.name = QStringLiteral("Report");
    sheets.append(initial);
    currentSheetIndex = 0;
}

QString XlsxWriter::sanitizeSheetName(const QString &name)
{
    // Excel sheet names: <=31 chars, and none of \ / ? * [ ] :
    QString sanitized = name;
    sanitized.replace(QRegularExpression("[\\\\/?*\\[\\]:]"), " ");
    sanitized = sanitized.trimmed();
    if (sanitized.isEmpty())
        sanitized = QStringLiteral("Report");
    if (sanitized.length() > 31)
        sanitized = sanitized.left(31);
    return sanitized;
}

void XlsxWriter::setSheetName(const QString &name)
{
    if (sheets.isEmpty())
    {
        Sheet s;
        s.name = QStringLiteral("Report");
        sheets.append(s);
        currentSheetIndex = 0;
    }
    sheets[currentSheetIndex].name = sanitizeSheetName(name);
}

void XlsxWriter::setColumnWidths(const QVector<double> &charWidths)
{
    if (currentSheetIndex >= 0 && currentSheetIndex < sheets.size())
        sheets[currentSheetIndex].colWidths = charWidths;
}

void XlsxWriter::setFrozenRows(int rows_)
{
    if (currentSheetIndex >= 0 && currentSheetIndex < sheets.size())
        sheets[currentSheetIndex].frozenRows = qMax(0, rows_);
}

void XlsxWriter::addRow(const QVector<Cell> &cells)
{
    if (currentSheetIndex >= 0 && currentSheetIndex < sheets.size())
        sheets[currentSheetIndex].rows.append(cells);
}

void XlsxWriter::addBlankRow()
{
    if (currentSheetIndex >= 0 && currentSheetIndex < sheets.size())
        sheets[currentSheetIndex].rows.append(QVector<Cell>());
}

void XlsxWriter::addWorksheet(const QString &name)
{
    const QString base = sanitizeSheetName(name);
    QString candidate = base;
    int suffix = 2;

    auto exists = [this](const QString &n) {
        for (const Sheet &s : sheets)
            if (s.name.compare(n, Qt::CaseInsensitive) == 0)
                return true;
        return false;
    };

    while (exists(candidate))
    {
        const QString tag = QString(" (%1)").arg(suffix++);
        if (base.length() + tag.length() > 31)
            candidate = base.left(31 - tag.length()) + tag;
        else
            candidate = base + tag;
    }

    Sheet s;
    s.name = candidate;
    sheets.append(s);
    currentSheetIndex = sheets.size() - 1;
}

void XlsxWriter::selectSheet(int index)
{
    if (index >= 0 && index < sheets.size())
        currentSheetIndex = index;
}

// ---------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------

QString XlsxWriter::xmlEscape(const QString &s)
{
    QString out;
    out.reserve(s.size());

    for (const QChar &ch : s)
    {
        ushort u = ch.unicode();
        switch (u)
        {
        case '&':  out += QStringLiteral("&amp;");  break;
        case '<':  out += QStringLiteral("&lt;");   break;
        case '>':  out += QStringLiteral("&gt;");   break;
        case '"':  out += QStringLiteral("&quot;"); break;
        case '\'': out += QStringLiteral("&apos;"); break;
        default:
            // XML 1.0 disallows raw control characters other than tab/LF/CR -
            // strip them rather than emit a file that fails to parse if a
            // stray one ever ends up in a host/branch name.
            if (u < 0x20 && u != 0x09 && u != 0x0A && u != 0x0D)
                continue;
            out += ch;
        }
    }
    return out;
}

QString XlsxWriter::columnLetter(int idx1Based)
{
    QString s;
    int n = idx1Based;
    while (n > 0)
    {
        int rem = (n - 1) % 26;
        s.prepend(QChar('A' + rem));
        n = (n - 1) / 26;
    }
    return s;
}

static void appendU16(QByteArray &buf, quint16 v)
{
    buf.append(char(v & 0xFF));
    buf.append(char((v >> 8) & 0xFF));
}

static void appendU32(QByteArray &buf, quint32 v)
{
    buf.append(char(v & 0xFF));
    buf.append(char((v >> 8) & 0xFF));
    buf.append(char((v >> 16) & 0xFF));
    buf.append(char((v >> 24) & 0xFF));
}

static void dosTimeDate(const QDateTime &dt, quint16 *outTime, quint16 *outDate)
{
    QTime t = dt.time();
    QDate d = dt.date();
    *outTime = quint16((t.hour() << 11) | (t.minute() << 5) | (t.second() / 2));
    *outDate = quint16(((qMax(1980, d.year()) - 1980) << 9) | (d.month() << 5) | d.day());
}

quint32 XlsxWriter::crc32(const QByteArray &data)
{
    // Standard CRC-32 (zlib/PKZIP variant, polynomial 0xEDB88320),
    // table-based. Built once and cached.
    static quint32 table[256];
    static bool tableReady = false;
    if (!tableReady)
    {
        for (quint32 i = 0; i < 256; i++)
        {
            quint32 c = i;
            for (int k = 0; k < 8; k++)
                c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[i] = c;
        }
        tableReady = true;
    }

    quint32 crc = 0xFFFFFFFFu;
    const unsigned char *bytes = reinterpret_cast<const unsigned char *>(data.constData());
    const int n = data.size();
    for (int i = 0; i < n; i++)
        crc = table[(crc ^ bytes[i]) & 0xFFu] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

// Packs a set of (name, data) parts into a ZIP archive using the "stored"
// (method 0, uncompressed) entry type - valid per the ZIP spec and exactly
// what's needed here: no zlib/deflate dependency required. General-purpose
// bit 11 (0x0800) is set on every entry so UTF-8 file names/content are
// interpreted correctly by any reader (Excel included).
QByteArray XlsxWriter::buildZip(const QVector<QPair<QString, QByteArray>> &files)
{
    quint16 dosTime, dosDate;
    dosTimeDate(QDateTime::currentDateTime(), &dosTime, &dosDate);

    QByteArray out;
    QByteArray central;
    QVector<quint32> offsets;
    offsets.reserve(files.size());

    for (const auto &f : files)
    {
        const QByteArray nameBytes = f.first.toUtf8();
        const QByteArray &data = f.second;
        const quint32 crc = crc32(data);

        offsets.append(quint32(out.size()));

        appendU32(out, 0x04034b50u);              // local file header sig
        appendU16(out, 20);                        // version needed
        appendU16(out, 0x0800);                    // flags: UTF-8 names
        appendU16(out, 0);                          // compression: stored
        appendU16(out, dosTime);
        appendU16(out, dosDate);
        appendU32(out, crc);
        appendU32(out, quint32(data.size()));       // compressed size
        appendU32(out, quint32(data.size()));       // uncompressed size
        appendU16(out, quint16(nameBytes.size()));
        appendU16(out, 0);                           // extra field length
        out += nameBytes;
        out += data;
    }

    for (int i = 0; i < files.size(); i++)
    {
        const QByteArray nameBytes = files[i].first.toUtf8();
        const QByteArray &data = files[i].second;
        const quint32 crc = crc32(data);

        appendU32(central, 0x02014b50u);            // central dir header sig
        appendU16(central, 20);                       // version made by
        appendU16(central, 20);                       // version needed
        appendU16(central, 0x0800);
        appendU16(central, 0);
        appendU16(central, dosTime);
        appendU16(central, dosDate);
        appendU32(central, crc);
        appendU32(central, quint32(data.size()));
        appendU32(central, quint32(data.size()));
        appendU16(central, quint16(nameBytes.size()));
        appendU16(central, 0);                        // extra length
        appendU16(central, 0);                        // comment length
        appendU16(central, 0);                        // disk number start
        appendU16(central, 0);                        // internal attrs
        appendU32(central, 0);                        // external attrs
        appendU32(central, offsets[i]);                // local header offset
        central += nameBytes;
    }

    const quint32 cdOffset = quint32(out.size());
    out += central;

    appendU32(out, 0x06054b50u);                    // end of central dir sig
    appendU16(out, 0);                                // disk number
    appendU16(out, 0);                                // cd start disk
    appendU16(out, quint16(files.size()));
    appendU16(out, quint16(files.size()));
    appendU32(out, quint32(central.size()));
    appendU32(out, cdOffset);
    appendU16(out, 0);                                // comment length

    return out;
}

// ---------------------------------------------------------------------
// OOXML part builders
// ---------------------------------------------------------------------

QString XlsxWriter::buildContentTypesXml() const
{
    QString xml = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">\n"
        "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>\n"
        "<Default Extension=\"xml\" ContentType=\"application/xml\"/>\n"
        "<Override PartName=\"/xl/workbook.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml\"/>\n"
        "<Override PartName=\"/xl/styles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml\"/>\n"
        "<Override PartName=\"/docProps/core.xml\" ContentType=\"application/vnd.openxmlformats-package.core-properties+xml\"/>\n"
        "<Override PartName=\"/docProps/app.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.extended-properties+xml\"/>\n");

    const int count = qMax(1, sheets.size());
    for (int i = 0; i < count; i++)
    {
        xml += QStringLiteral("<Override PartName=\"/xl/worksheets/sheet%1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>\n")
            .arg(i + 1);
    }
    xml += QStringLiteral("</Types>");
    return xml;
}

QString XlsxWriter::buildRootRelsXml() const
{
    return QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">\n"
        "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"xl/workbook.xml\"/>\n"
        "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/package/2006/relationships/metadata/core-properties\" Target=\"docProps/core.xml\"/>\n"
        "<Relationship Id=\"rId3\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/extended-properties\" Target=\"docProps/app.xml\"/>\n"
        "</Relationships>");
}

QString XlsxWriter::buildWorkbookXml() const
{
    QString xml = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<workbook xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" "
        "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\">\n"
        "<fileVersion appName=\"xl\"/><workbookPr date1904=\"0\"/>\n"
        "<sheets>\n");

    const int count = qMax(1, sheets.size());
    for (int i = 0; i < count; i++)
    {
        const QString name = (i < sheets.size()) ? sheets[i].name : QStringLiteral("Report");
        xml += QStringLiteral("<sheet name=\"%1\" sheetId=\"%2\" r:id=\"rId%3\"/>\n")
            .arg(xmlEscape(name))
            .arg(i + 1)
            .arg(i + 1);
    }
    xml += QStringLiteral("</sheets>\n</workbook>");
    return xml;
}

QString XlsxWriter::buildWorkbookRelsXml() const
{
    QString xml = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">\n");

    const int count = qMax(1, sheets.size());
    for (int i = 0; i < count; i++)
    {
        xml += QStringLiteral("<Relationship Id=\"rId%1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" Target=\"worksheets/sheet%1.xml\"/>\n")
            .arg(i + 1);
    }
    xml += QStringLiteral("<Relationship Id=\"rId%1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" Target=\"styles.xml\"/>\n")
        .arg(count + 1);
    xml += QStringLiteral("</Relationships>");
    return xml;
}

// Fixed palette matching CellStyle enum 1:1 by index
QString XlsxWriter::buildStylesXml() const
{
    return QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<styleSheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">\n"
        "<fonts count=\"9\">\n"
        "  <!-- 0: Regular 11pt -->\n"
        "  <font><sz val=\"11\"/><color rgb=\"FF1A1A1A\"/><name val=\"Calibri\"/></font>\n"
        "  <!-- 1: Bold 11pt -->\n"
        "  <font><b/><sz val=\"11\"/><color rgb=\"FF1A1A1A\"/><name val=\"Calibri\"/></font>\n"
        "  <!-- 2: Title 14pt Bold -->\n"
        "  <font><b/><sz val=\"14\"/><color rgb=\"FF1F2937\"/><name val=\"Calibri\"/></font>\n"
        "  <!-- 3: Subtitle 10pt Italic Muted -->\n"
        "  <font><i/><sz val=\"10\"/><color rgb=\"FF667085\"/><name val=\"Calibri\"/></font>\n"
        "  <!-- 4: Status UP / Success (Dark Green) -->\n"
        "  <font><b/><sz val=\"10\"/><color rgb=\"FF0E6251\"/><name val=\"Calibri\"/></font>\n"
        "  <!-- 5: Status DOWN / Critical (Dark Red) -->\n"
        "  <font><b/><sz val=\"10\"/><color rgb=\"FF922B21\"/><name val=\"Calibri\"/></font>\n"
        "  <!-- 6: Status Warning (Dark Amber) -->\n"
        "  <font><b/><sz val=\"10\"/><color rgb=\"FF7D6608\"/><name val=\"Calibri\"/></font>\n"
        "  <!-- 7: KPI Value (15pt Bold) -->\n"
        "  <font><b/><sz val=\"15\"/><color rgb=\"FF1F2937\"/><name val=\"Calibri\"/></font>\n"
        "  <!-- 8: KPI Label (9pt Bold Muted) -->\n"
        "  <font><b/><sz val=\"9\"/><color rgb=\"FF5D6D7E\"/><name val=\"Calibri\"/></font>\n"
        "</fonts>\n"
        "<fills count=\"9\">\n"
        "  <!-- 0: none -->\n"
        "  <fill><patternFill patternType=\"none\"/></fill>\n"
        "  <!-- 1: gray125 -->\n"
        "  <fill><patternFill patternType=\"gray125\"/></fill>\n"
        "  <!-- 2: HeaderRow (Soft Blue) -->\n"
        "  <fill><patternFill patternType=\"solid\"><fgColor rgb=\"FFD9E1F2\"/><bgColor indexed=\"64\"/></patternFill></fill>\n"
        "  <!-- 3: GroupLabel (Soft Gray) -->\n"
        "  <fill><patternFill patternType=\"solid\"><fgColor rgb=\"FFF2F2F2\"/><bgColor indexed=\"64\"/></patternFill></fill>\n"
        "  <!-- 4: Soft Green (Grand Total / Status UP) -->\n"
        "  <fill><patternFill patternType=\"solid\"><fgColor rgb=\"FFE2EFDA\"/><bgColor indexed=\"64\"/></patternFill></fill>\n"
        "  <!-- 5: Soft Red (Status DOWN / Critical) -->\n"
        "  <fill><patternFill patternType=\"solid\"><fgColor rgb=\"FFFADBD8\"/><bgColor indexed=\"64\"/></patternFill></fill>\n"
        "  <!-- 6: Soft Orange/Yellow (Warning) -->\n"
        "  <fill><patternFill patternType=\"solid\"><fgColor rgb=\"FFFDEBD0\"/><bgColor indexed=\"64\"/></patternFill></fill>\n"
        "  <!-- 7: KPI Background (Light Cool Gray) -->\n"
        "  <fill><patternFill patternType=\"solid\"><fgColor rgb=\"FFEAEDED\"/><bgColor indexed=\"64\"/></patternFill></fill>\n"
        "  <!-- 8: HeaderDark (Slate Blue / Accent Header) -->\n"
        "  <fill><patternFill patternType=\"solid\"><fgColor rgb=\"FFB4C6E7\"/><bgColor indexed=\"64\"/></patternFill></fill>\n"
        "</fills>\n"
        "<borders count=\"2\">\n"
        "  <border><left/><right/><top/><bottom/><diagonal/></border>\n"
        "  <border>\n"
        "    <left style=\"thin\"><color rgb=\"FFD0D3D4\"/></left>\n"
        "    <right style=\"thin\"><color rgb=\"FFD0D3D4\"/></right>\n"
        "    <top style=\"thin\"><color rgb=\"FFD0D3D4\"/></top>\n"
        "    <bottom style=\"thin\"><color rgb=\"FFD0D3D4\"/></bottom>\n"
        "    <diagonal/>\n"
        "  </border>\n"
        "</borders>\n"
        "<cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/></cellStyleXfs>\n"
        "<cellXfs count=\"17\">\n"
        "  <!-- 0  Normal         --> <xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\"/>\n"
        "  <!-- 1  Bold           --> <xf numFmtId=\"0\" fontId=\"1\" fillId=\"0\" borderId=\"0\" xfId=\"0\" applyFont=\"1\"/>\n"
        "  <!-- 2  Title          --> <xf numFmtId=\"0\" fontId=\"2\" fillId=\"0\" borderId=\"0\" xfId=\"0\" applyFont=\"1\"/>\n"
        "  <!-- 3  Subtitle       --> <xf numFmtId=\"0\" fontId=\"3\" fillId=\"0\" borderId=\"0\" xfId=\"0\" applyFont=\"1\"/>\n"
        "  <!-- 4  HeaderRow      --> <xf numFmtId=\"0\" fontId=\"1\" fillId=\"2\" borderId=\"1\" xfId=\"0\" applyFont=\"1\" applyFill=\"1\" applyBorder=\"1\" applyAlignment=\"1\"><alignment horizontal=\"center\" vertical=\"center\" wrapText=\"1\"/></xf>\n"
        "  <!-- 5  GroupLabel     --> <xf numFmtId=\"0\" fontId=\"1\" fillId=\"3\" borderId=\"0\" xfId=\"0\" applyFont=\"1\" applyFill=\"1\"/>\n"
        "  <!-- 6  Number2dp      --> <xf numFmtId=\"2\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\" applyNumberFormat=\"1\"/>\n"
        "  <!-- 7  NumberInt      --> <xf numFmtId=\"1\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\" applyNumberFormat=\"1\"/>\n"
        "  <!-- 8  TotalLabel     --> <xf numFmtId=\"0\" fontId=\"1\" fillId=\"4\" borderId=\"1\" xfId=\"0\" applyFont=\"1\" applyFill=\"1\" applyBorder=\"1\"/>\n"
        "  <!-- 9  TotalNumber2dp --> <xf numFmtId=\"2\" fontId=\"1\" fillId=\"4\" borderId=\"1\" xfId=\"0\" applyFont=\"1\" applyFill=\"1\" applyBorder=\"1\" applyNumberFormat=\"1\"/>\n"
        "  <!-- 10 TotalNumberInt --> <xf numFmtId=\"1\" fontId=\"1\" fillId=\"4\" borderId=\"1\" xfId=\"0\" applyFont=\"1\" applyFill=\"1\" applyBorder=\"1\" applyNumberFormat=\"1\"/>\n"
        "  <!-- 11 StatusUp       --> <xf numFmtId=\"0\" fontId=\"4\" fillId=\"4\" borderId=\"1\" xfId=\"0\" applyFont=\"1\" applyFill=\"1\" applyBorder=\"1\" applyAlignment=\"1\"><alignment horizontal=\"center\" vertical=\"center\"/></xf>\n"
        "  <!-- 12 StatusDown     --> <xf numFmtId=\"0\" fontId=\"5\" fillId=\"5\" borderId=\"1\" xfId=\"0\" applyFont=\"1\" applyFill=\"1\" applyBorder=\"1\" applyAlignment=\"1\"><alignment horizontal=\"center\" vertical=\"center\"/></xf>\n"
        "  <!-- 13 StatusWarning  --> <xf numFmtId=\"0\" fontId=\"6\" fillId=\"6\" borderId=\"1\" xfId=\"0\" applyFont=\"1\" applyFill=\"1\" applyBorder=\"1\" applyAlignment=\"1\"><alignment horizontal=\"center\" vertical=\"center\"/></xf>\n"
        "  <!-- 14 KpiLabel       --> <xf numFmtId=\"0\" fontId=\"8\" fillId=\"7\" borderId=\"1\" xfId=\"0\" applyFont=\"1\" applyFill=\"1\" applyBorder=\"1\" applyAlignment=\"1\"><alignment horizontal=\"center\" vertical=\"center\"/></xf>\n"
        "  <!-- 15 KpiValue       --> <xf numFmtId=\"0\" fontId=\"7\" fillId=\"7\" borderId=\"1\" xfId=\"0\" applyFont=\"1\" applyFill=\"1\" applyBorder=\"1\" applyAlignment=\"1\"><alignment horizontal=\"center\" vertical=\"center\"/></xf>\n"
        "  <!-- 16 HeaderDark     --> <xf numFmtId=\"0\" fontId=\"1\" fillId=\"8\" borderId=\"1\" xfId=\"0\" applyFont=\"1\" applyFill=\"1\" applyBorder=\"1\" applyAlignment=\"1\"><alignment horizontal=\"center\" vertical=\"center\" wrapText=\"1\"/></xf>\n"
        "</cellXfs>\n"
        "<cellStyles count=\"1\"><cellStyle name=\"Normal\" xfId=\"0\" builtinId=\"0\"/></cellStyles>\n"
        "</styleSheet>");
}

QString XlsxWriter::buildSheetXml(const Sheet &sheet) const
{
    QString sheetData;
    int maxCol = 0;

    for (int r = 0; r < sheet.rows.size(); r++)
    {
        const int rowNum = r + 1;
        const QVector<Cell> &cells = sheet.rows[r];

        QString rowCells;
        bool anyCell = false;

        for (int c = 0; c < cells.size(); c++)
        {
            const Cell &cell = cells[c];
            if (cell.empty)
                continue;

            anyCell = true;
            const int colNum = c + 1;
            maxCol = qMax(maxCol, colNum);
            const QString ref = columnLetter(colNum) + QString::number(rowNum);

            if (cell.isNumber)
            {
                rowCells += QStringLiteral("<c r=\"%1\" s=\"%2\"><v>%3</v></c>")
                    .arg(ref)
                    .arg(int(cell.style))
                    .arg(cell.number, 0, 'f', 2);
            }
            else
            {
                rowCells += QStringLiteral("<c r=\"%1\" t=\"inlineStr\" s=\"%2\"><is><t xml:space=\"preserve\">%3</t></is></c>")
                    .arg(ref)
                    .arg(int(cell.style))
                    .arg(xmlEscape(cell.text));
            }
        }

        if (anyCell)
            sheetData += QStringLiteral("<row r=\"%1\">%2</row>").arg(rowNum).arg(rowCells);
        else
            sheetData += QStringLiteral("<row r=\"%1\"/>").arg(rowNum);
    }

    const int lastRow = qMax(1, sheet.rows.size());
    const QString dimRef = QStringLiteral("A1:%1%2").arg(columnLetter(qMax(1, maxCol))).arg(lastRow);

    QString colsXml;
    if (!sheet.colWidths.isEmpty())
    {
        colsXml = QStringLiteral("<cols>");
        for (int i = 0; i < sheet.colWidths.size(); i++)
        {
            colsXml += QStringLiteral("<col min=\"%1\" max=\"%1\" width=\"%2\" customWidth=\"1\"/>")
                .arg(i + 1)
                .arg(sheet.colWidths[i], 0, 'f', 2);
        }
        colsXml += QStringLiteral("</cols>");
    }

    QString sheetViews;
    if (sheet.frozenRows > 0)
    {
        sheetViews = QStringLiteral(
            "<sheetViews><sheetView tabSelected=\"1\" workbookViewId=\"0\">"
            "<pane ySplit=\"%1\" topLeftCell=\"A%2\" activePane=\"bottomLeft\" state=\"frozen\"/>"
            "</sheetView></sheetViews>")
            .arg(sheet.frozenRows)
            .arg(sheet.frozenRows + 1);
    }
    else
    {
        sheetViews = QStringLiteral("<sheetViews><sheetView tabSelected=\"1\" workbookViewId=\"0\"/></sheetViews>");
    }

    return QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
        "<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
        "<dimension ref=\"%1\"/>%2<sheetFormatPr defaultRowHeight=\"15\"/>%3"
        "<sheetData>%4</sheetData>"
        "</worksheet>")
        .arg(dimRef, sheetViews, colsXml, sheetData);
}

QString XlsxWriter::buildCoreXml() const
{
    const QString ts = QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyy-MM-ddThh:mm:ss"));
    const QString titleName = (!sheets.isEmpty() && !sheets[0].name.isEmpty()) ? sheets[0].name : QStringLiteral("NetworkMonitor Report");
    return QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
        "<cp:coreProperties xmlns:cp=\"http://schemas.openxmlformats.org/package/2006/metadata/core-properties\" "
        "xmlns:dc=\"http://purl.org/dc/elements/1.1/\" xmlns:dcterms=\"http://purl.org/dc/terms/\" "
        "xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\">"
        "<dc:title>%1</dc:title><dc:creator>NetworkMonitor</dc:creator>"
        "<dcterms:created xsi:type=\"dcterms:W3CDTF\">%2Z</dcterms:created>"
        "</cp:coreProperties>").arg(xmlEscape(titleName), ts);
}

QString XlsxWriter::buildAppXml() const
{
    QString xml = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
        "<Properties xmlns=\"http://schemas.openxmlformats.org/officeDocument/2006/extended-properties\" "
        "xmlns:vt=\"http://schemas.openxmlformats.org/officeDocument/2006/docPropsVTypes\">"
        "<Application>NetworkMonitor</Application>"
        "<TitlesOfParts>"
        "<vt:vector size=\"%1\" baseType=\"lpstr\">").arg(sheets.size());

    for (const Sheet &s : sheets)
        xml += QStringLiteral("<vt:lpstr>%1</vt:lpstr>").arg(xmlEscape(s.name));

    xml += QStringLiteral("</vt:vector></TitlesOfParts></Properties>");
    return xml;
}

// ---------------------------------------------------------------------
// save()
// ---------------------------------------------------------------------

bool XlsxWriter::save(const QString &filePath, QString *errorOut) const
{
    QVector<QPair<QString, QByteArray>> files;
    files.append({QStringLiteral("[Content_Types].xml"), buildContentTypesXml().toUtf8()});
    files.append({QStringLiteral("_rels/.rels"), buildRootRelsXml().toUtf8()});
    files.append({QStringLiteral("xl/workbook.xml"), buildWorkbookXml().toUtf8()});
    files.append({QStringLiteral("xl/_rels/workbook.xml.rels"), buildWorkbookRelsXml().toUtf8()});
    files.append({QStringLiteral("xl/styles.xml"), buildStylesXml().toUtf8()});

    const int count = qMax(1, sheets.size());
    for (int i = 0; i < count; i++)
    {
        const QString partName = QStringLiteral("xl/worksheets/sheet%1.xml").arg(i + 1);
        const Sheet &sheet = (i < sheets.size()) ? sheets[i] : Sheet{};
        files.append({partName, buildSheetXml(sheet).toUtf8()});
    }

    files.append({QStringLiteral("docProps/core.xml"), buildCoreXml().toUtf8()});
    files.append({QStringLiteral("docProps/app.xml"), buildAppXml().toUtf8()});

    const QByteArray zipData = buildZip(files);

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly))
    {
        if (errorOut)
            *errorOut = file.errorString();
        return false;
    }

    const qint64 written = file.write(zipData);
    file.close();

    if (written != zipData.size())
    {
        if (errorOut)
            *errorOut = QStringLiteral("Could not write the full file to disk.");
        return false;
    }

    return true;
}
