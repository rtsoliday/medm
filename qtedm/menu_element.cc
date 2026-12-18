#include "menu_element.h"

#include <algorithm>
#include <array>

#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QCoreApplication>
#include <QEvent>
#include <QFont>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPalette>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QStyle>
#include <QStyleOptionComboBox>
#include <QStylePainter>
#include <QWheelEvent>

#include "legacy_fonts.h"
#include "cursor_utils.h"
#include "pv_name_utils.h"
#include "window_utils.h"
#include "medm_widget_state.h"

class CenteredDisplayComboBox : public QComboBox
{
public:
  explicit CenteredDisplayComboBox(QWidget *parent = nullptr)
    : QComboBox(parent)
  {
  }

  void setDisplayTextOverride(const QString &text)
  {
    if (displayTextOverride_ == text) {
      return;
    }
    displayTextOverride_ = text;
    update();
  }

protected:
  /* QComboBox steps its index and emits activated() for each wheel notch,
   * which would write the channel while the pointer merely passes over the
   * menu. MEDM's option menu ignores the wheel; pass it to the parent. */
  void wheelEvent(QWheelEvent *event) override
  {
    event->ignore();
  }

  void paintEvent(QPaintEvent *event) override
  {
    Q_UNUSED(event);

    QStylePainter painter(this);
    QStyleOptionComboBox option;
    initStyleOption(&option);

    /* Draw the frame without the style's wide arrow area, then a small
     * arrow at the right like Motif's cascade indicator, so the label has
     * nearly the whole width, as in MEDM's option menu. */
    QStyleOptionComboBox frameOption(option);
    frameOption.currentText.clear();
    frameOption.currentIcon = QIcon();
    frameOption.subControls &= ~QStyle::SC_ComboBoxArrow;
    painter.drawComplexControl(QStyle::CC_ComboBox, frameOption);

    constexpr int kFrame = 3;
    const QRect inner = rect().adjusted(kFrame, kFrame, -kFrame, -kFrame);
    if (!inner.isValid()) {
      return;
    }
    const int arrowSize = std::clamp(inner.height() / 2, 4, 9);
    const QRect arrowRect(inner.right() - arrowSize + 1,
        inner.top() + (inner.height() - arrowSize) / 2, arrowSize, arrowSize);
    QStyleOption arrowOption(option);
    arrowOption.rect = arrowRect;
    style()->drawPrimitive(QStyle::PE_IndicatorArrowDown, &arrowOption,
        &painter, this);

    QRect textRect = inner;
    textRect.setRight(arrowRect.left() - 2);
    if (!textRect.isValid()) {
      return;
    }

    const bool enabled = option.state & QStyle::State_Enabled;
    const QColor textColor = enabled
        ? palette().color(QPalette::ButtonText)
        : palette().color(QPalette::Disabled, QPalette::ButtonText);
    const QString displayText = displayTextOverride_.isEmpty()
        ? option.currentText
        : displayTextOverride_;
    /* Motif clips a label that does not fit rather than eliding it. */
    const bool fits = fontMetrics().horizontalAdvance(displayText)
        <= textRect.width();
    painter.setPen(textColor);
    painter.setClipRect(textRect);
    /* Center vertically with integer division, as Motif does; Qt's own
     * centering puts a line with an odd spare height a pixel lower. */
    const QFontMetrics metrics = fontMetrics();
    const int lineHeight = metrics.ascent() + metrics.descent();
    const int textTop = textRect.top()
        + (textRect.height() - lineHeight) / 2;
    painter.drawText(QRect(textRect.left(), textTop, textRect.width(),
                         lineHeight),
        Qt::AlignTop | (fits ? Qt::AlignHCenter : Qt::AlignLeft)
            | Qt::TextDontClip,
        displayText);
  }

private:
  QString displayTextOverride_;
};

namespace {

constexpr auto kEditModePlaceholder = "Menu";

QColor alarmColorForSeverity(short severity)
{
  switch (severity) {
  case 0:
    return QColor(0, 205, 0);
  case 1:
    return QColor(255, 255, 0);
  case 2:
    return QColor(255, 0, 0);
  case 3:
    return QColor(255, 255, 255);
  default:
    return QColor(204, 204, 204);
  }
}

const std::array<QString, 16> &menuFontAliases()
{
  static const std::array<QString, 16> kAliases = {
      QStringLiteral("widgetDM_4"), QStringLiteral("widgetDM_6"),
      QStringLiteral("widgetDM_8"), QStringLiteral("widgetDM_10"),
      QStringLiteral("widgetDM_12"), QStringLiteral("widgetDM_14"),
      QStringLiteral("widgetDM_16"), QStringLiteral("widgetDM_18"),
      QStringLiteral("widgetDM_20"), QStringLiteral("widgetDM_22"),
      QStringLiteral("widgetDM_24"), QStringLiteral("widgetDM_30"),
      QStringLiteral("widgetDM_36"), QStringLiteral("widgetDM_40"),
      QStringLiteral("widgetDM_48"), QStringLiteral("widgetDM_60"),
  };
  return kAliases;
}

QFont medmMenuFontForHeight(int widgetHeight)
{
  const int availableHeight = std::max(1, widgetHeight - 8);
  QFont fallback;

  const auto &aliases = menuFontAliases();
  for (auto it = aliases.rbegin(); it != aliases.rend(); ++it) {
    const QFont font = LegacyFonts::font(*it);
    if (font.family().isEmpty()) {
      continue;
    }

    fallback = font;
    const QFontMetrics metrics(font);
    if (metrics.ascent() + metrics.descent() <= availableHeight) {
      return font;
    }
  }

  return fallback;
}

} // namespace

MenuElement::MenuElement(QWidget *parent)
  : QWidget(parent)
  , comboBox_(new CenteredDisplayComboBox(this))
{
  setAutoFillBackground(false);
  setAttribute(Qt::WA_OpaquePaintEvent, false);

  comboBox_->setEditable(false);
  comboBox_->setFocusPolicy(Qt::NoFocus);
  comboBox_->setContextMenuPolicy(Qt::NoContextMenu);
  comboBox_->setAttribute(Qt::WA_TransparentForMouseEvents, true);
  comboBox_->setAutoFillBackground(true);
  comboBox_->setCursor(CursorUtils::arrowCursor());
  comboBox_->installEventFilter(this);

  QObject::connect(comboBox_, QOverload<int>::of(&QComboBox::activated),
      this, [this](int index) {
        if (!executeMode_) {
          return;
        }
        if (!runtimeConnected_ || !runtimeWriteAccess_) {
          if (runtimeConnected_) {
            QApplication::beep();
          }
          QSignalBlocker blocker(comboBox_);
          updateDisplayedRuntimeValue();
          return;
        }
        if (activationCallback_) {
          activationCallback_(index);
        }
      });

  populateSampleItems();

  foregroundColor_ = palette().color(QPalette::WindowText);
  backgroundColor_ = palette().color(QPalette::Window);
  applyPaletteColors();
  updateSelectionVisual();
  updateComboBoxEnabledState();
  updateComboBoxFont();
}

void MenuElement::setSelected(bool selected)
{
  if (selected_ == selected) {
    return;
  }
  selected_ = selected;
  updateSelectionVisual();
  update();
}

bool MenuElement::isSelected() const
{
  return selected_;
}

QColor MenuElement::foregroundColor() const
{
  return foregroundColor_;
}

void MenuElement::setForegroundColor(const QColor &color)
{
  QColor effective = color.isValid() ? color : palette().color(QPalette::WindowText);
  if (foregroundColor_ == effective) {
    return;
  }
  foregroundColor_ = effective;
  applyPaletteColors();
  update();
}

QColor MenuElement::backgroundColor() const
{
  return backgroundColor_;
}

void MenuElement::setBackgroundColor(const QColor &color)
{
  QColor effective = color.isValid() ? color : palette().color(QPalette::Window);
  if (backgroundColor_ == effective) {
    return;
  }
  backgroundColor_ = effective;
  applyPaletteColors();
  update();
}

TextColorMode MenuElement::colorMode() const
{
  return colorMode_;
}

void MenuElement::setColorMode(TextColorMode mode)
{
  if (colorMode_ == mode) {
    return;
  }
  colorMode_ = mode;
  if (executeMode_) {
    applyPaletteColors();
  }
  update();
}

QString MenuElement::channel() const
{
  return channel_;
}

void MenuElement::setChannel(const QString &channel)
{
  const QString normalized = PvNameUtils::normalizePvName(channel);
  if (channel_ == normalized) {
    return;
  }
  channel_ = normalized;
  updateToolTip();
}

void MenuElement::setExecuteMode(bool execute)
{
  const MedmWidgetUnmanagedUpdate unmanaged(*this,
      [this]() { return executeMode_ && !runtimeConnected_; });
  if (executeMode_ == execute) {
    return;
  }
  executeMode_ = execute;
  if (comboBox_) {
    comboBox_->setAttribute(Qt::WA_TransparentForMouseEvents, !executeMode_);
    QSignalBlocker blocker(comboBox_);
    comboBox_->clear();
    comboBox_->setDisplayTextOverride(QString());
    if (!executeMode_) {
      populateSampleItems();
    }
  }

  runtimeConnected_ = false;
  runtimeReadAccessKnown_ = false;
  runtimeReadAccess_ = false;
  runtimeWriteAccess_ = false;
  runtimeValueOutOfRange_ = false;
  runtimeSeverity_ = 0;
  runtimeValue_ = -1;
  if (!executeMode_) {
    runtimeLabels_.clear();
  }

  updateComboBoxEnabledState();
  updateComboBoxCursor();
  applyPaletteColors();
  updateSelectionVisual();
  updateComboBoxFont();
  updateToolTip();
  update();
}

bool MenuElement::isExecuteMode() const
{
  return executeMode_;
}

void MenuElement::setRuntimeConnected(bool connected)
{
  const MedmWidgetUnmanagedUpdate unmanaged(*this,
      [this]() { return executeMode_ && !runtimeConnected_; });
  if (runtimeConnected_ == connected) {
    return;
  }
  runtimeConnected_ = connected;
  if (!runtimeConnected_) {
    runtimeReadAccessKnown_ = false;
    runtimeReadAccess_ = false;
  }
  if (!executeMode_) {
    return;
  }
  updateComboBoxEnabledState();
  updateComboBoxCursor();
  applyPaletteColors();
  update();
}

void MenuElement::setRuntimeReadAccessKnown(bool known)
{
  if (runtimeReadAccessKnown_ == known) {
    return;
  }
  runtimeReadAccessKnown_ = known;
  if (!executeMode_) {
    return;
  }
  updateComboBoxEnabledState();
  updateComboBoxCursor();
  applyPaletteColors();
  update();
}

void MenuElement::setRuntimeSeverity(short severity)
{
  short clamped = std::clamp<short>(severity, 0, 3);
  if (runtimeSeverity_ == clamped) {
    return;
  }
  runtimeSeverity_ = clamped;
  if (executeMode_ && colorMode_ == TextColorMode::kAlarm) {
    applyPaletteColors();
    update();
  }
}

void MenuElement::setRuntimeReadAccess(bool readAccess)
{
  if (runtimeReadAccess_ == readAccess) {
    return;
  }
  runtimeReadAccess_ = readAccess;
  if (!executeMode_) {
    return;
  }
  updateComboBoxEnabledState();
  updateComboBoxCursor();
  applyPaletteColors();
  update();
}

void MenuElement::setRuntimeWriteAccess(bool writeAccess)
{
  if (runtimeWriteAccess_ == writeAccess) {
    return;
  }
  runtimeWriteAccess_ = writeAccess;
  if (!executeMode_) {
    return;
  }
  updateComboBoxCursor();
}

void MenuElement::setRuntimeLabels(const QStringList &labels)
{
  if (runtimeLabels_ == labels) {
    return;
  }
  runtimeLabels_ = labels;
  if (!executeMode_ || !comboBox_) {
    return;
  }

  QSignalBlocker blocker(comboBox_);
  comboBox_->clear();
  comboBox_->addItems(runtimeLabels_);
  updateDisplayedRuntimeValue();
  updateComboBoxEnabledState();
  updateComboBoxCursor();
  applyPaletteColors();
  updateComboBoxFont();
  update();
}

void MenuElement::setRuntimeValue(int value)
{
  runtimeValue_ = value;
  if (!executeMode_ || !comboBox_) {
    return;
  }
  QSignalBlocker blocker(comboBox_);
  updateDisplayedRuntimeValue();
}

void MenuElement::setActivationCallback(const std::function<void(int)> &callback)
{
  activationCallback_ = callback;
}

void MenuElement::resizeEvent(QResizeEvent *event)
{
  QWidget::resizeEvent(event);
  if (comboBox_) {
    comboBox_->setGeometry(rect());
  }
  updateComboBoxFont();
}

void MenuElement::paintEvent(QPaintEvent *event)
{
  QWidget::paintEvent(event);

  if (executeMode_ && !shouldShowRuntimeComboBox()) {
    QPainter painter(this);
    const QColor fallback = (runtimeConnected_ && runtimeReadAccessKnown_
            && !runtimeReadAccess_)
        ? QColor(Qt::black)
        : QColor(Qt::white);
    painter.fillRect(rect(), fallback);
  }

  if (!selected_) {
    return;
  }

  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing, false);
  QPen pen(Qt::black);
  pen.setStyle(Qt::DashLine);
  pen.setWidth(1);
  painter.setPen(pen);
  painter.setBrush(Qt::NoBrush);
  painter.drawRect(rect().adjusted(0, 0, -1, -1));
}

QColor MenuElement::effectiveForegroundColor() const
{
  if (executeMode_ && colorMode_ == TextColorMode::kAlarm) {
    return alarmColorForSeverity(runtimeSeverity_);
  }
  if (foregroundColor_.isValid()) {
    return foregroundColor_;
  }
  return palette().color(QPalette::WindowText);
}

QColor MenuElement::effectiveBackgroundColor() const
{
  if (executeMode_ && !shouldShowRuntimeComboBox()) {
    return QColor(Qt::white);
  }
  if (backgroundColor_.isValid()) {
    return backgroundColor_;
  }
  return palette().color(QPalette::Window);
}

bool MenuElement::shouldShowRuntimeComboBox() const
{
  if (!executeMode_) {
    return true;
  }
  if (channel_.trimmed().isEmpty()) {
    return false;
  }
  return runtimeConnected_ && !runtimeLabels_.isEmpty();
}

void MenuElement::applyPaletteColors()
{
  if (!comboBox_) {
    return;
  }
  if (!shouldShowRuntimeComboBox()) {
    comboBox_->hide();
    return;
  }
  comboBox_->show();
  QPalette pal = comboBox_->palette();
  const QColor fg = effectiveForegroundColor();
  const QColor bg = effectiveBackgroundColor();
  pal.setColor(QPalette::Text, fg);
  pal.setColor(QPalette::WindowText, fg);
  pal.setColor(QPalette::ButtonText, fg);
  pal.setColor(QPalette::Base, bg);
  pal.setColor(QPalette::Button, bg);
  pal.setColor(QPalette::Window, bg);
  comboBox_->setPalette(pal);
  comboBox_->update();
}

void MenuElement::updateSelectionVisual()
{
  applyPaletteColors();
}

void MenuElement::populateSampleItems()
{
  if (!comboBox_) {
    return;
  }
  comboBox_->addItem(QString::fromLatin1(kEditModePlaceholder));
  comboBox_->setDisplayTextOverride(QString());
  comboBox_->setCurrentIndex(0);
  updateComboBoxFont();
  updateToolTip();
}

QString MenuElement::invalidRuntimeValueText() const
{
  return QStringLiteral("Invalid (%1)").arg(runtimeValue_);
}

void MenuElement::updateDisplayedRuntimeValue()
{
  if (!comboBox_) {
    return;
  }

  runtimeValueOutOfRange_ = executeMode_ && runtimeValue_ >= 0
      && !runtimeLabels_.isEmpty()
      && runtimeValue_ >= comboBox_->count();

  if (runtimeValue_ >= 0 && runtimeValue_ < comboBox_->count()) {
    comboBox_->setDisplayTextOverride(QString());
    comboBox_->setCurrentIndex(runtimeValue_);
  } else {
    comboBox_->setCurrentIndex(-1);
    comboBox_->setDisplayTextOverride(
        runtimeValueOutOfRange_ ? invalidRuntimeValueText() : QString());
  }

  comboBox_->update();
  updateToolTip();
}

void MenuElement::updateComboBoxEnabledState()
{
  if (!comboBox_) {
    return;
  }
  if (executeMode_) {
    comboBox_->setEnabled(runtimeConnected_ && runtimeReadAccess_);
  } else {
    comboBox_->setEnabled(true);
  }
}

void MenuElement::updateComboBoxCursor()
{
  if (!comboBox_) {
    return;
  }
  if (executeMode_) {
    comboBox_->setCursor(runtimeWriteAccess_ ? CursorUtils::arrowCursor()
                                             : CursorUtils::forbiddenCursor());
  } else {
    comboBox_->setCursor(CursorUtils::arrowCursor());
  }
}

void MenuElement::updateComboBoxFont()
{
  if (!comboBox_) {
    return;
  }
  /* As in MEDM, the font depends on the menu height only. */
  const QFont font = medmMenuFontForHeight(height());
  if (font.family().isEmpty()) {
    return;
  }
  if (comboBox_->font() != font) {
    comboBox_->setFont(font);
  }
  if (QAbstractItemView *view = comboBox_->view()) {
    if (view->font() != font) {
      view->setFont(font);
    }
  }
}

void MenuElement::updateToolTip()
{
  if (!comboBox_) {
    return;
  }
  comboBox_->setToolTip(QString());
}

void MenuElement::mousePressEvent(QMouseEvent *event)
{
  // Forward middle button and right-click events to parent window for PV info functionality
  if (executeMode_ && (event->button() == Qt::MiddleButton || event->button() == Qt::RightButton)) {
    if (forwardMouseEventToParent(event)) {
      return;
    }
  }
  // Forward left clicks to parent when PV Info picking mode is active
  if (executeMode_ && event->button() == Qt::LeftButton && isParentWindowInPvInfoMode(this)) {
    if (forwardMouseEventToParent(event)) {
      return;
    }
  }
  QWidget::mousePressEvent(event);
}

bool MenuElement::eventFilter(QObject *watched, QEvent *event)
{
  if (watched == comboBox_ && executeMode_ && event
      && (event->type() == QEvent::MouseButtonPress
          || event->type() == QEvent::MouseButtonRelease)) {
    auto *mouseEvent = static_cast<QMouseEvent *>(event);
    if (mouseEvent->button() == Qt::MiddleButton
        || mouseEvent->button() == Qt::RightButton) {
      if (forwardMouseEventToParent(mouseEvent)) {
        return true;
      }
    }
    if (mouseEvent->button() == Qt::LeftButton
        && isParentWindowInPvInfoMode(this)) {
      if (forwardMouseEventToParent(mouseEvent)) {
        return true;
      }
    }
  }
  return QWidget::eventFilter(watched, event);
}

bool MenuElement::forwardMouseEventToParent(QMouseEvent *event) const
{
  if (!event) {
    return false;
  }
  QWidget *target = window();
  if (!target) {
    return false;
  }
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
  const QPointF globalPosF = event->globalPosition();
  const QPoint globalPoint = globalPosF.toPoint();
  const QPointF localPos = target->mapFromGlobal(globalPoint);
  QMouseEvent forwarded(event->type(), localPos, localPos, globalPosF,
      event->button(), event->buttons(), event->modifiers());
#else
  const QPoint globalPoint = event->globalPos();
  const QPointF localPos = target->mapFromGlobal(globalPoint);
  QMouseEvent forwarded(event->type(), localPos, localPos,
      QPointF(globalPoint), event->button(), event->buttons(),
      event->modifiers());
#endif
  QCoreApplication::sendEvent(target, &forwarded);
  return true;
}
