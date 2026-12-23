#pragma once

// A picture as a logo on the silkscreen, the solder mask or a drawing layer: chosen, seen as it will be printed, sized
// and put on the board.

#include <QDialog>
#include <string>

#include "ctrlboard/core/Logo.h"
#include "ctrlboard/mcp/Session.h"

class LengthBox;
class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QSlider;
class QTimer;

class LogoDialog : public QDialog {
    Q_OBJECT
public:
    LogoDialog(ctrlboard::mcp::Session& session, QWidget* parent = nullptr);

    bool openPicture(const QString& path);   // false: it cannot be read; the window says why
    const ctrlboard::core::Logo& logo() const { return m_logo; }
    int placed() const { return m_placed; }  // the first of its drawings on the board, -1 before

protected:
    void accept() override;

private:
    void trace();
    ctrlboard::mcp::Session& m_session;
    std::string m_bytes;
    ctrlboard::core::Logo m_logo;
    int m_placed = -1;
    QLabel* m_file = nullptr;
    QLabel* m_words = nullptr;
    QWidget* m_picture = nullptr;
    LengthBox* m_width = nullptr;
    LengthBox* m_height = nullptr;
    LengthBox* m_x = nullptr;
    LengthBox* m_y = nullptr;
    QComboBox* m_ink = nullptr;
    QComboBox* m_layer = nullptr;
    QSlider* m_threshold = nullptr;
    QPushButton* m_ok = nullptr;
    QTimer* m_later = nullptr;
};
