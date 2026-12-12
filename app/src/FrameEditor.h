#pragma once

#include <QDialog>

#include "ctrlboard/core/Schematic.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLineEdit;
class QTableWidget;
class FramePreview;

// The sheet of the schematic and its frame: what is written in the title
// block, the paper, and the frame itself, whose border and title block are
// edited here as tables of lines and texts with a picture beside them.
// Frames of one's own are kept as .ctrlframe files in a folder of the user.
class FrameEditor : public QDialog {
    Q_OBJECT

public:
    FrameEditor(const ctrlboard::core::SheetInfo& sheet, const ctrlboard::core::FrameTemplate& frame, const QString& project,
                QWidget* parent = nullptr);

    ctrlboard::core::SheetInfo sheet() const;
    ctrlboard::core::FrameTemplate frame() const;
    void setFrame(const ctrlboard::core::FrameTemplate& frame);

    // The folder of the user's frames, and what is in it.
    static QString framesFolder();
    static std::vector<ctrlboard::core::FrameTemplate> ownFrames();
    bool saveOwn(const QString& name);
    bool removeOwn(const QString& name);
    // Puts a picture (PNG, JPEG, SVG; a logo) into the title block. False when the file is no picture.
    bool addImage(const QString& path);

    // For the tests.
    QTableWidget* linesTable() const { return m_lines; }
    QTableWidget* textsTable() const { return m_texts; }
    QTableWidget* imagesTable() const { return m_images; }
    QComboBox* frameChoice() const { return m_frames; }
    QComboBox* paperChoice() const { return m_paper; }
    // "Use for all sheets": the title block and the paper go to every sheet of the schematic, as KiCad's
    // "Export to other sheets".
    bool forAllSheets() const;
    QLineEdit* field(const QString& name) const;
    QString preview() const { return m_previewSvg; }

private:
    void listFrames(const QString& choose);
    void refresh();
    void addRow(QTableWidget* table);
    void removeRow(QTableWidget* table);

    QString m_project;
    bool m_filling = false;
    QLineEdit* m_title = nullptr;
    QLineEdit* m_number = nullptr;
    QLineEdit* m_revision = nullptr;
    QLineEdit* m_date = nullptr;
    QLineEdit* m_author = nullptr;
    QLineEdit* m_company = nullptr;
    QComboBox* m_paper = nullptr;
    QComboBox* m_orientation = nullptr;
    QDoubleSpinBox* m_userWidth = nullptr;
    QDoubleSpinBox* m_userHeight = nullptr;
    QLineEdit* m_comments[9] = {};
    QCheckBox* m_allSheets = nullptr;
    QComboBox* m_frames = nullptr;
    QLineEdit* m_name = nullptr;
    QDoubleSpinBox* m_margin = nullptr;
    QDoubleSpinBox* m_gap = nullptr;
    QCheckBox* m_zones = nullptr;
    QDoubleSpinBox* m_zoneSize = nullptr;
    QDoubleSpinBox* m_blockWidth = nullptr;
    QDoubleSpinBox* m_blockHeight = nullptr;
    QTableWidget* m_lines = nullptr;
    QTableWidget* m_texts = nullptr;
    QTableWidget* m_images = nullptr;
    FramePreview* m_preview = nullptr;
    QString m_previewSvg;
    ctrlboard::core::Point m_origin;
};
