// src/screens/equity_research/EquityAiResearchTab.cpp
#include "screens/equity_research/EquityAiResearchTab.h"

#include "ai_chat/ChatBubbleFactory.h"
#include "ai_chat/LlmService.h"
#include "ui/theme/Theme.h"

#include <QApplication>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QScrollBar>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>

namespace fincept::screens {

namespace col = fincept::ui::colors;
namespace fnt = fincept::ui::fonts;

static constexpr int kUserColMaxWidth = 560;
static constexpr int kAiColMaxWidth   = 680;

EquityAiResearchTab::EquityAiResearchTab(QWidget* parent) : QWidget(parent) {
    build_ui();
    connect(&ai_chat::LlmService::instance(), &ai_chat::LlmService::finished_streaming,
            this, &EquityAiResearchTab::on_streaming_done, Qt::UniqueConnection);
}

void EquityAiResearchTab::set_symbol(const QString& symbol) {
    if (symbol.isEmpty() || symbol == current_symbol_)
        return;
    current_symbol_ = symbol;
    reset_for_symbol(symbol);
}

void EquityAiResearchTab::reset_for_symbol(const QString& symbol) {
    history_.clear();
    streaming_ = false;
    streaming_bubble_ = nullptr;

    // Clear old message bubbles (keep the trailing stretch at count-1)
    while (messages_layout_->count() > 1) {
        QLayoutItem* item = messages_layout_->takeAt(0);
        if (item->widget())
            item->widget()->deleteLater();
        delete item;
    }

    symbol_context_lbl_->setText(QString("Analyzing: <b>%1</b>").arg(symbol));
    set_input_enabled(true);

    history_.push_back({"system",
        QString("You are a professional equity research analyst. The user is researching %1. "
                "Provide concise, data-driven insights covering fundamentals, valuation, "
                "risks, and investment catalysts. Be direct and professional. "
                "Format responses clearly with sections when helpful.")
            .arg(symbol)});

    add_message_bubble("system",
        QString("AI Research Assistant ready for **%1**.\n\n"
                "Use the quick prompts above or ask any research question below.")
            .arg(symbol));
}

// ── UI Construction ───────────────────────────────────────────────────────────

void EquityAiResearchTab::build_ui() {
    setStyleSheet(QString("background:%1;").arg(col::BG_BASE()));

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // ── Context bar ───────────────────────────────────────────────────────
    auto* ctx_bar = new QWidget;
    ctx_bar->setFixedHeight(38);
    ctx_bar->setStyleSheet(QString("background:%1;border-bottom:1px solid %2;")
                               .arg(col::BG_SURFACE(), col::BORDER_DIM()));
    auto* ctx_hl = new QHBoxLayout(ctx_bar);
    ctx_hl->setContentsMargins(16, 0, 16, 0);
    ctx_hl->setSpacing(12);

    symbol_context_lbl_ = new QLabel("Select a symbol to begin research");
    symbol_context_lbl_->setStyleSheet(
        QString("color:%1;font-size:%2px;").arg(col::TEXT_SECONDARY()).arg(fnt::SMALL));
    ctx_hl->addWidget(symbol_context_lbl_, 1);

    auto* model_lbl = new QLabel;
    if (ai_chat::LlmService::instance().is_configured()) {
        model_lbl->setText(QString("%1 · %2")
                               .arg(ai_chat::LlmService::instance().active_provider(),
                                    ai_chat::LlmService::instance().active_model()));
    } else {
        model_lbl->setText("No LLM configured — see Settings");
    }
    model_lbl->setStyleSheet(
        QString("color:%1;font-size:%2px;").arg(col::TEXT_DIM()).arg(fnt::TINY));
    ctx_hl->addWidget(model_lbl);
    root->addWidget(ctx_bar);

    // ── Quick prompt chips ────────────────────────────────────────────────
    auto* qp_bar = new QWidget;
    qp_bar->setFixedHeight(42);
    qp_bar->setStyleSheet(QString("background:%1;border-bottom:1px solid %2;")
                              .arg(col::BG_RAISED(), col::BORDER_DIM()));
    auto* qp_hl = new QHBoxLayout(qp_bar);
    qp_hl->setContentsMargins(12, 6, 12, 6);
    qp_hl->setSpacing(8);

    struct QuickPrompt { QString label; QString prompt; };
    const QList<QuickPrompt> prompts = {
        {"Investment Thesis",
         "Provide a concise investment thesis for %1, covering the bull and bear cases."},
        {"Key Risks",
         "What are the top 5 key risks for %1? Include regulatory, competitive, and macro risks."},
        {"Financial Summary",
         "Summarize the key financial metrics and trends for %1: revenue growth, margins, and valuation multiples."},
        {"Competitive Position",
         "How does %1 compare to its main competitors? What is its competitive moat or differentiation?"},
    };

    for (const auto& qp : prompts) {
        auto* btn = new QPushButton(qp.label);
        btn->setFixedHeight(28);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setStyleSheet(
            QString("QPushButton{background:transparent;color:%1;border:1px solid %2;"
                    "border-radius:0px;font-size:%3px;padding:0 10px;}"
                    "QPushButton:hover{background:rgba(217,119,6,0.12);border-color:%4;color:%4;}"
                    "QPushButton:disabled{color:%5;border-color:%6;}")
                .arg(col::TEXT_SECONDARY(), col::BORDER_MED())
                .arg(fnt::TINY)
                .arg(col::AMBER(), col::TEXT_DIM(), col::BORDER_DIM()));

        const QString prompt_template = qp.prompt;
        connect(btn, &QPushButton::clicked, this, [this, prompt_template]() {
            if (current_symbol_.isEmpty() || streaming_)
                return;
            input_box_->setPlainText(prompt_template.arg(current_symbol_));
            on_send();
        });
        qp_hl->addWidget(btn);
    }
    qp_hl->addStretch();
    root->addWidget(qp_bar);

    // ── Messages scroll area ──────────────────────────────────────────────
    scroll_area_ = new QScrollArea;
    scroll_area_->setWidgetResizable(true);
    scroll_area_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll_area_->setStyleSheet(
        QString("QScrollArea{background:%1;border:none;}"
                "QScrollBar:vertical{background:transparent;width:5px;margin:2px;}"
                "QScrollBar::handle:vertical{background:%2;border-radius:0px;min-height:30px;}"
                "QScrollBar::handle:vertical:hover{background:%3;}"
                "QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0;}")
            .arg(col::BG_BASE(), col::BORDER_MED(), col::BORDER_BRIGHT()));

    messages_container_ = new QWidget;
    messages_container_->setStyleSheet(QString("background:%1;").arg(col::BG_BASE()));

    messages_layout_ = new QVBoxLayout(messages_container_);
    messages_layout_->setContentsMargins(16, 16, 16, 16);
    messages_layout_->setSpacing(8);
    messages_layout_->addStretch(); // anchor bubbles at bottom

    scroll_area_->setWidget(messages_container_);
    root->addWidget(scroll_area_, 1);

    // ── Input bar ─────────────────────────────────────────────────────────
    auto* input_bar = new QWidget;
    input_bar->setStyleSheet(QString("background:%1;border-top:1px solid %2;")
                                 .arg(col::BG_SURFACE(), col::BORDER_DIM()));
    auto* ia_hl = new QHBoxLayout(input_bar);
    ia_hl->setContentsMargins(12, 10, 12, 10);
    ia_hl->setSpacing(8);

    input_box_ = new QPlainTextEdit;
    input_box_->setFixedHeight(44);
    input_box_->setPlaceholderText("Ask a research question… (Ctrl+Enter to send)");
    input_box_->setStyleSheet(
        QString("QPlainTextEdit{background:%1;color:%2;border:1px solid %3;"
                "border-radius:0px;padding:6px 12px;font-size:%4px;}"
                "QPlainTextEdit:focus{border-color:%5;}")
            .arg(col::BG_BASE(), col::TEXT_PRIMARY(), col::BORDER_MED())
            .arg(fnt::SMALL)
            .arg(col::AMBER()));
    input_box_->installEventFilter(this);

    send_btn_ = new QPushButton("ASK");
    send_btn_->setFixedSize(60, 44);
    send_btn_->setCursor(Qt::PointingHandCursor);
    send_btn_->setStyleSheet(
        QString("QPushButton{background:%1;color:%2;border:none;border-radius:0px;"
                "font-size:%3px;font-weight:700;}"
                "QPushButton:hover:enabled{background:%4;}"
                "QPushButton:disabled{background:%5;color:%6;}")
            .arg(col::AMBER(), col::BG_BASE())
            .arg(fnt::SMALL)
            .arg(col::ORANGE(), col::BG_RAISED(), col::TEXT_DIM()));
    connect(send_btn_, &QPushButton::clicked, this, &EquityAiResearchTab::on_send);

    ia_hl->addWidget(input_box_, 1);
    ia_hl->addWidget(send_btn_);
    root->addWidget(input_bar);
}

// ── Event filter (Ctrl+Enter to send) ────────────────────────────────────────

bool EquityAiResearchTab::eventFilter(QObject* obj, QEvent* event) {
    if (obj == input_box_ && event->type() == QEvent::KeyPress) {
        auto* ke = static_cast<QKeyEvent*>(event);
        if ((ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) &&
            (ke->modifiers() & Qt::ControlModifier)) {
            on_send();
            return true;
        }
    }
    return QWidget::eventFilter(obj, event);
}

// ── Slots ─────────────────────────────────────────────────────────────────────

void EquityAiResearchTab::on_send() {
    if (streaming_)
        return;
    const QString text = input_box_->toPlainText().trimmed();
    if (text.isEmpty())
        return;

    if (current_symbol_.isEmpty()) {
        add_message_bubble("system", "Please select a stock symbol first.");
        return;
    }
    if (!ai_chat::LlmService::instance().is_configured()) {
        add_message_bubble("system",
                           "No LLM provider configured. Go to **Settings > LLM Configuration** "
                           "to set up a provider.");
        return;
    }

    input_box_->clear();
    set_input_enabled(false);
    streaming_ = true;

    add_message_bubble("user", text);
    history_.push_back({"user", text});
    scroll_to_bottom();

    std::vector<ai_chat::ConversationMessage> hist_copy = history_;
    QPointer<EquityAiResearchTab> self = this;
    auto first_chunk = std::make_shared<bool>(true);

    // ToolPolicy::None — research tab has no need for navigation or MCP tools.
    ai_chat::LlmService::instance().chat_streaming(
        text, hist_copy,
        [self, first_chunk](const QString& chunk, bool done) {
            QMetaObject::invokeMethod(
                qApp,
                [self, chunk, done, first_chunk]() {
                    if (!self)
                        return;
                    if (*first_chunk && !chunk.isEmpty()) {
                        *first_chunk = false;
                        self->streaming_bubble_ = self->add_streaming_bubble();
                        self->scroll_to_bottom();
                    }
                    self->on_stream_chunk(chunk, done);
                },
                Qt::QueuedConnection);
        },
        ai_chat::LlmService::ToolPolicy::None);
}

void EquityAiResearchTab::on_stream_chunk(const QString& chunk, bool done) {
    QLabel* bubble = streaming_bubble_;
    if (!bubble)
        return;
    if (!chunk.isEmpty()) {
        ai_chat::ChatBubbleFactory::append_streaming_chunk(bubble, chunk);
        scroll_to_bottom();
    }
    Q_UNUSED(done)
}

void EquityAiResearchTab::on_streaming_done(ai_chat::LlmResponse response) {
    if (!streaming_)
        return; // not our request
    streaming_ = false;

    if (!streaming_bubble_ && response.success && !response.content.isEmpty())
        streaming_bubble_ = add_streaming_bubble();

    set_input_enabled(true);

    if (!response.success) {
        if (streaming_bubble_) {
            const QString err = response.error.isEmpty()
                                    ? QStringLiteral("Error: request failed")
                                    : (QStringLiteral("Error: ") + response.error);
            ai_chat::ChatBubbleFactory::replace_streaming_text(streaming_bubble_, err);
        }
        streaming_bubble_ = nullptr;
        return;
    }

    if (response.content.isEmpty()) {
        if (streaming_bubble_)
            ai_chat::ChatBubbleFactory::replace_streaming_text(streaming_bubble_,
                                                               "(empty response from model)");
        streaming_bubble_ = nullptr;
        return;
    }

    if (streaming_bubble_) {
        const QString acc = streaming_bubble_->property("acc").toString();
        ai_chat::ChatBubbleFactory::finalize_streaming(streaming_bubble_,
                                                       acc.isEmpty() ? response.content : acc);
        streaming_bubble_ = nullptr;
    }

    history_.push_back({"assistant", response.content});
    scroll_to_bottom();
    input_box_->setFocus();
}

// ── Helpers ───────────────────────────────────────────────────────────────────

void EquityAiResearchTab::add_message_bubble(const QString& role, const QString& content) {
    ai_chat::ChatBubbleFactory::Options opts;
    opts.role                = role;
    opts.content             = content;
    opts.show_footer         = (role == "assistant");
    opts.user_col_max_width  = kUserColMaxWidth;
    opts.ai_col_max_width    = kAiColMaxWidth;
    auto b = ai_chat::ChatBubbleFactory::build(opts);
    messages_layout_->insertWidget(messages_layout_->count() - 1, b.row);
}

QLabel* EquityAiResearchTab::add_streaming_bubble() {
    ai_chat::ChatBubbleFactory::Options opts;
    opts.role                = "assistant";
    opts.show_footer         = true;
    opts.user_col_max_width  = kUserColMaxWidth;
    opts.ai_col_max_width    = kAiColMaxWidth;
    auto b = ai_chat::ChatBubbleFactory::build_streaming(opts);
    messages_layout_->insertWidget(messages_layout_->count() - 1, b.row);
    return b.body;
}

void EquityAiResearchTab::scroll_to_bottom() {
    QTimer::singleShot(50, this, [this]() {
        if (scroll_area_ && scroll_area_->verticalScrollBar())
            scroll_area_->verticalScrollBar()->setValue(
                scroll_area_->verticalScrollBar()->maximum());
    });
}

void EquityAiResearchTab::set_input_enabled(bool enabled) {
    if (input_box_)
        input_box_->setEnabled(enabled);
    if (send_btn_)
        send_btn_->setEnabled(enabled);
}

} // namespace fincept::screens
