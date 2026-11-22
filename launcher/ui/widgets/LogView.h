#pragma once
#include <QAbstractItemView>
#include <QPlainTextEdit>

#include "logs/TerminalFormatting.h"

class QAbstractItemModel;

class LogView : public QPlainTextEdit {
    Q_OBJECT
   public:
    explicit LogView(QWidget* parent = nullptr);
    virtual ~LogView();

    virtual void setModel(QAbstractItemModel* model);
    QAbstractItemModel* model() const;

   public slots:
    void setWordWrap(bool wrapping);
    void setColorLines(bool colorLines);
    void findNext(const QString& what, bool reverse);
    void scrollToBottom();

   protected slots:
    void repopulate();
    // note: this supports only appending
    void rowsInserted(const QModelIndex& parent, int first, int last);
    void rowsAboutToBeInserted(const QModelIndex& parent, int first, int last);
    // note: this supports only removing from front
    void rowsRemoved(const QModelIndex& parent, int first, int last);
    void modelDestroyed(QObject* model);

   protected:
    /// the format of a run of text with the colors the server gave it
    QTextCharFormat styledFormat(const QTextCharFormat& base, const TerminalFormatting::Style& style) const;
    /// a color of the terminal palette or an exact color, made readable on the background
    QColor resolve(const TerminalFormatting::Color& color, const QColor& background) const;
    void changeEvent(QEvent* event) override;

    QAbstractItemModel* m_model = nullptr;
    QTextCharFormat* m_defaultFormat = nullptr;
    bool m_scroll = false;
    bool m_scrolling = false;
    bool m_colorLines = true;
};
