#pragma once

#include <functional>

#include <QPointer>
#include <QWidget>

class QCheckBox;
class QFont;
class QPalette;
class QPlainTextEdit;

/* The QtEDM Message Window: one window that collects the messages in
 * MessageLog, as the MEDM Message Window collects what medmPostMsg() and
 * medmPrintf() write.
 *
 * It is a top-level window of its own and not a dialog of the main window,
 * for the reason MEDM gives: a dialog is iconified together with its
 * parent, and operators keep the main window iconified. */
class MessageWindow : public QWidget
{
public:
  MessageWindow(const QPalette &palette, const QFont &buttonFont,
      const QFont &textFont, QWidget *mainWindow);

  /* Shows the window and gives it the focus. For the View menu. */
  void showAndRaise();

  /* Shows the window above the others without taking the keyboard focus
   * from whatever the operator is typing into. For posted messages. */
  void showWithoutActivating();

  /* Appends the messages posted since the last call. Returns true if one
   * of them was important. */
  bool syncFromLog();

  /* Appends the new messages and, if one was important and raising is
   * turned on, shows the window. */
  void handleNewMessages();

  /* Empties the window and the log, as MEDM's Clear button does. */
  void clearMessages();

  bool raiseOnImportant() const;
  void setRaiseOnImportant(bool enabled);
  /* Called when the user changes the check box. */
  void setRaiseOnImportantChanged(std::function<void(bool)> callback);

  QString text() const;

private:
  void appendHeader(const QString &verb);
  void printMessages();
  void showMainWindow();

  QPlainTextEdit *text_ = nullptr;
  QCheckBox *raiseCheckBox_ = nullptr;
  QPointer<QWidget> mainWindow_;
  std::function<void(bool)> raiseChanged_;
  quint64 lastShownSequence_ = 0;
};
