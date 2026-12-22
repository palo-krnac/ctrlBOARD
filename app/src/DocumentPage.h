#pragma once

#include <memory>
#include <string>
#include <vector>

#include <QWidget>

namespace ctrlboard::core {
struct Mesh3;
}
namespace ctrlboard::io {
struct Scene;
}

// A file of a project shown on a tab of the program: a PDF, a picture, a text with its marks, a table (CSV,
// XLSX, ODS), a document (ODT, DOCX), a 3D model (STEP, STL, VRML), manufacturing files. Only to look at: nothing
// is written. What the program cannot show gets a page that says so, with a button for the file's own program.
class DocumentPage : public QWidget {
    Q_OBJECT
public:
    enum class Kind { Pdf, Picture, Text, Markdown, Table, Writing, Model, Manufacturing, Unknown };

    explicit DocumentPage(const QString& path, QWidget* parent = nullptr);

    // What a file is: by its ending, and one without a known ending by whether it reads as text.
    static Kind kindOf(const QString& path);
    // The key of the tab a file is on: the file itself, or for a Gerber or drill file its folder - they are
    // looked at together.
    static QString keyOf(const QString& path);

    QString path() const { return m_path; }
    QString key() const { return keyOf(m_path); }
    Kind kind() const { return m_kind; }
    QString title() const { return m_title; }
    // Why the file is not shown; empty when it is.
    QString problem() const { return m_problem; }

private:
    QWidget* contents();
    QWidget* notShown(const QString& why);

    QString m_path, m_title, m_problem;
    Kind m_kind = Kind::Unknown;
};

// A 3D model to turn with the left button, move with the right or the middle one, and bring nearer with the wheel.
class ModelView : public QWidget {
    Q_OBJECT
public:
    explicit ModelView(const std::shared_ptr<const ctrlboard::core::Mesh3>& model, QWidget* parent = nullptr);
    bool drawn() const;

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    void renderModel(bool fine);
    std::shared_ptr<ctrlboard::io::Scene> m_scene;
    QPixmap m_picture;
    double m_yaw = -35, m_pitch = 35, m_zoom = 1;
    QPointF m_shift;
    QPoint m_last;
    int m_dragging = 0;   // 1 = turning, 2 = moving
    class QTimer* m_settle = nullptr;
};

// Office files are ZIP archives of XML: the sheets of a table as rows of texts, and the paragraphs of a writing.
struct OfficeSheet {
    QString name;
    std::vector<QStringList> rows;
};
// XLSX or ODS; throws std::runtime_error when the bytes are neither.
std::vector<OfficeSheet> readOfficeSheets(const std::string& bytes);
// DOCX or ODT, as HTML with its headings, lists and tables.
QString readOfficeWriting(const std::string& bytes);
// The rows of a CSV file; the separator (comma, semicolon or tab) is found from the first lines.
std::vector<QStringList> readCsv(const QString& text);
// A VRML 2.0 model (.wrl) as KiCad and most CAD programs write it, in millimetres.
std::shared_ptr<const ctrlboard::core::Mesh3> readVrml(const std::string& text);
