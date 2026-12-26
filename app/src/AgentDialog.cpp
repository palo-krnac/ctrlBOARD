#include "AgentDialog.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include "McpHttpServer.h"
#include "Settings.h"

AgentDialog::AgentDialog(McpHttpServer* server, Switch turn, QWidget* parent) : QDialog(parent), m_server(server) {
    setObjectName(QStringLiteral("agentDialog"));
    setWindowTitle(tr("AI Agent (MCP)"));
    setMinimumWidth(620);

    auto* layout = new QVBoxLayout(this);
    auto* about = new QLabel(tr("An AI agent connected here works on the board that is open. Only an agent with the key is let in; "
                                                    "give the key to no one you would not let draw on your board."),
                             this);
    about->setWordWrap(true);
    layout->addWidget(about);
    auto* on = new QCheckBox(tr("Let AI agents in"), this);
    on->setObjectName(QStringLiteral("agentOn"));
    on->setChecked(server != nullptr);
    on->setEnabled(static_cast<bool>(turn));
    connect(on, &QCheckBox::toggled, this, [this, turn](bool wanted) {
        m_server = turn(wanted);
        showServer();
    });
    layout->addWidget(on);

    const auto copyButton = [this](auto text) {
        auto* button = new QPushButton(tr("Copy"), this);
        button->setAutoDefault(false);
        connect(button, &QPushButton::clicked, this, [text] { QApplication::clipboard()->setText(text()); });
        return button;
    };
    auto* form = new QFormLayout;
    auto* where = m_address = new QLineEdit(this);
    where->setObjectName(QStringLiteral("agentAddress"));
    where->setReadOnly(true);
    auto* whereRow = new QHBoxLayout;
    whereRow->addWidget(where);
    whereRow->addWidget(copyButton([where] { return where->text(); }));
    form->addRow(tr("Address"), whereRow);

    m_key = new QLineEdit(this);
    m_key->setObjectName(QStringLiteral("agentKey"));
    m_key->setReadOnly(true);
    m_key->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    auto* renew = new QPushButton(tr("New Key"), this);
    renew->setObjectName(QStringLiteral("agentNewKey"));
    renew->setAutoDefault(false);
    renew->setToolTip(tr("Agents that have the old key are let in no more"));
    auto* keyRow = new QHBoxLayout;
    keyRow->addWidget(m_key);
    keyRow->addWidget(copyButton([this] { return m_key->text(); }));
    keyRow->addWidget(renew);
    form->addRow(tr("Key"), keyRow);
    layout->addLayout(form);

    layout->addWidget(new QLabel(tr("For the settings of an MCP client:"), this));
    m_command = new QPlainTextEdit(this);
    m_command->setObjectName(QStringLiteral("agentCommand"));
    m_command->setReadOnly(true);
    m_command->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_command->setMaximumHeight(m_command->fontMetrics().lineSpacing() * 13);
    layout->addWidget(m_command);
    auto* commandRow = new QHBoxLayout;
    commandRow->addStretch();
    commandRow->addWidget(copyButton([this] { return m_command->toPlainText(); }));
    layout->addLayout(commandRow);
    auto* other = new QLabel(tr("Other programs send it with every request, in the header Authorization: Bearer and the key."), this);
    other->setWordWrap(true);
    layout->addWidget(other);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    connect(renew, &QPushButton::clicked, this, [this] {
        const QString key = Settings::newAgentKey();
        if (m_server) m_server->setKey(key);
        showKey(key);
    });
    showServer();
}

void AgentDialog::showServer() {
    const QString address = m_server ? m_server->address() : QString();
    m_address->setText(address);
    m_address->setPlaceholderText(m_server && address.isEmpty() ? tr("MCP: no free port") : QString());
    showKey(Settings::agentKey());
}

void AgentDialog::showKey(const QString& key) {
    m_key->setText(key);
    m_key->setCursorPosition(0);
    const QString address = m_server ? m_server->address() : QString();
    const QJsonObject server{{QStringLiteral("type"), QStringLiteral("http")},
                             {QStringLiteral("url"), address.isEmpty() ? QStringLiteral("http://127.0.0.1:%1/mcp").arg(Settings::load().mcpPort) : address},
                             {QStringLiteral("headers"), QJsonObject{{QStringLiteral("Authorization"), QStringLiteral("Bearer ") + key}}}};
    m_command->setPlainText(QString::fromUtf8(QJsonDocument(QJsonObject{{QStringLiteral("mcpServers"), QJsonObject{{QStringLiteral("ctrleda"), server}}}}).toJson()));
}
