#ifndef XLSXWRITER_H
#define XLSXWRITER_H

#include <QString>
#include <QVector>
#include <QByteArray>
#include <QPair>
#include <QtGlobal>

// A minimal, dependency-free writer for real .xlsx (OOXML SpreadsheetML)
// files - single sheet, a small fixed palette of cell styles.
//
// Why hand-rolled instead of a library: this project only depends on Qt
// Widgets + Qt Network (see CMakeLists.txt), and the build machine has no
// guaranteed internet access to fetch a third-party xlsx library, so
// pulling one in risks breaking the build. A .xlsx file is just a ZIP of
// XML parts, and ZIP supports a "stored" (uncompressed) entry mode - so
// this needs no compression/zlib dependency either, only a CRC-32 (below)
// and manual little-endian byte packing.
//
// This has been validated outside the app while developing it: the exact
// same byte-for-byte format was round-tripped through Python's
// zipfile/openpyxl and rendered in LibreOffice Calc to confirm real
// spreadsheet apps open it cleanly (correct cell values, bold/fill
// styling, number formats, frozen header row, and UTF-8 / special-XML-char
// host names all survive the round trip).
class XlsxWriter
{
public:
    // Small fixed style palette - this class exists to produce one kind of
    // document (a grouped report table), not to be a general xlsx SDK, so
    // styles are named for what they're used for rather than exposing raw
    // font/fill knobs.
    enum CellStyle
    {
        Normal = 0,     // plain text
        Bold,           // plain bold text, no fill
        Title,          // large bold - report title row
        Subtitle,       // small italic muted - the "Period: ..." row
        HeaderRow,      // bold + fill, centered/wrapped - column headers
        GroupLabel,     // bold + light fill - a branch's section header
        Number2dp,      // plain number, "0.00"
        NumberInt,      // plain number, "0"
        TotalLabel,     // bold + distinct fill - grand-total row, text cells
        TotalNumber2dp, // bold + distinct fill, "0.00"
        TotalNumberInt, // bold + distinct fill, "0"
        StatusUp,       // green fill + bold dark green text (UP / 100% / Resolved)
        StatusDown,     // red/pink fill + bold dark red text (DOWN / Critical)
        StatusWarning,  // orange/yellow fill + bold amber text (Degraded / Warning)
        KpiLabel,       // bold centered small caption for KPI cards
        KpiValue,       // large bold centered value for KPI cards
        HeaderDark      // bold + darker accent fill for main section headers
    };

    // One worksheet cell. Cells are sparse - an "empty" cell (the default)
    // writes nothing at all for that column in that row, which is valid
    // OOXML and is how group/title rows that only use column A are built.
    struct Cell
    {
        bool empty = true;
        bool isNumber = false;
        QString text;
        double number = 0.0;
        CellStyle style = Normal;

        static Cell text_(const QString &t, CellStyle s = Normal);
        static Cell num(double n, CellStyle s = Number2dp);
        static Cell integer(int n, CellStyle s = NumberInt);
        static Cell empty_();
    };

    struct Sheet
    {
        QString name;
        QVector<double> colWidths;
        QVector<QVector<Cell>> rows;
        int frozenRows = 0;
    };

    XlsxWriter();

    // Sanitizes to Excel's sheet-name rules (<=31 chars, none of \/?*[]:) -
    // falls back to "Report" if that leaves nothing usable.
    void setSheetName(const QString &name);

    // One width (in Excel's "characters" unit) per column, left to right.
    void setColumnWidths(const QVector<double> &charWidths);

    // Freezes the given number of leading rows so they stay pinned while
    // the rest of the sheet scrolls (e.g. 4 keeps title/subtitle/blank/
    // header in view). 0 (the default) freezes nothing.
    void setFrozenRows(int rows);

    void addRow(const QVector<Cell> &cells);
    void addBlankRow();

    // Multi-sheet workbook support: adds a new worksheet and makes it active.
    void addWorksheet(const QString &name);
    void selectSheet(int index);
    int sheetCount() const { return sheets.size(); }
    int activeSheetIndex() const { return currentSheetIndex; }

    // Writes the .xlsx to disk. Returns false and fills *errorOut (when
    // given) on failure, e.g. the path can't be opened for writing.
    bool save(const QString &filePath, QString *errorOut = nullptr) const;

    static QString sanitizeSheetName(const QString &name);

private:
    QVector<Sheet> sheets;
    int currentSheetIndex = 0;

    QString buildContentTypesXml() const;
    QString buildRootRelsXml() const;
    QString buildWorkbookXml() const;
    QString buildWorkbookRelsXml() const;
    QString buildStylesXml() const;
    QString buildSheetXml(const Sheet &sheet) const;
    QString buildCoreXml() const;
    QString buildAppXml() const;

    static QString xmlEscape(const QString &s);
    static QString columnLetter(int idx1Based);
    static quint32 crc32(const QByteArray &data);
    static QByteArray buildZip(const QVector<QPair<QString, QByteArray>> &files);
};

#endif // XLSXWRITER_H
