// src/screens/equity_research/EquityAiResearchTab.h
#pragma once
#include "ai_chat/LlmService.h"

#include <QLabel>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>
#include <QWidget>

#include <vector>

namespace fincept::screens {

class EquityAiResearchTab : public QWidget {
    Q_OBJECT
  public:
    explicit EquityAiResearchTab(QWidget* parent = nullptr);
    void set_symbol(const QString& symbol);

  protected:
    bool eventFilter(QObject* obj, QEvent* event) override;

  private slots:
    void on_send();
    void on_stream_chunk(const QString& chunk, bool done);
    void on_streaming_done(ai_chat::LlmResponse response);

  private:
    void build_ui();
    void reset_for_symbol(const QString& symbol);
    void add_message_bubble(const QString& role, const QString& content);
    QLabel* add_streaming_bubble();
    void scroll_to_bottom();
    void set_input_enabled(bool enabled);

    QString current_symbol_;
    std::vector<ai_chat::ConversationMessage> history_;
    bool streaming_ = false;
    QPointer<QLabel> streaming_bubble_;

    QLabel* symbol_context_lbl_ = nullptr;
    QScrollArea* scroll_area_ = nullptr;
    QWidget* messages_container_ = nullptr;
    QVBoxLayout* messages_layout_ = nullptr;
    QPlainTextEdit* input_box_ = nullptr;
    QPushButton* send_btn_ = nullptr;
};

} // namespace fincept::screens
