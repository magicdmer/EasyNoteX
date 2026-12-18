#include "notewidget.h"
#include "ui_notewidget.h"
#include "helpfunc.h"
#include <QApplication>
#include <QFile>
#include <QSaveFile>
#include <QSettings>
#include <QDomDocument>
#include <QXmlSimpleReader>
#include <QImage>
#include <QDir>
#include <QBuffer>
#include <QCryptographicHash>
#include <QHBoxLayout>
#include <QFontComboBox>
#include <QShortcut>
#include <QSpinBox>
#include <QToolButton>
#include <QColorDialog>
#include <QFrame>
#include <QFontInfo>
#include <QIcon>
#include <QPixmap>
#include <QPainter>
#include <QPalette>
#include <QTextBlock>
#include <QTextBlockFormat>
#include <QTextFragment>
#include <QTextFrameFormat>
#include <QTextLength>
#include <QTextTable>
#include <QTextTableFormat>
#include <QVector>

#if defined(_MSC_VER) && (_MSC_VER >= 1600)
# pragma execution_character_set("utf-8")
#endif

QIcon NoteWidget::tableButtonIcon() const
{
    QPixmap pix(20, 20);
    pix.fill(Qt::transparent);

    QPainter painter(&pix);
    painter.setRenderHint(QPainter::Antialiasing, false);

    QColor color = QApplication::palette().color(QPalette::ButtonText);
    QPen pen(color);
    pen.setWidth(0);
    pen.setCosmetic(true);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);

    // 15x15 的正方形按 5px 一格精确九等分，保证图标更醒目且分割均匀。
    const QRect rect(2, 2, 15, 15);
    painter.drawRect(rect);
    painter.drawLine(7, 2, 7, 16);
    painter.drawLine(12, 2, 12, 16);
    painter.drawLine(2, 7, 16, 7);
    painter.drawLine(2, 12, 16, 12);

    painter.end();
    return QIcon(pix);
}

QIcon NoteWidget::checklistButtonIcon() const
{
    QPixmap pix(20, 20);
    pix.fill(Qt::transparent);

    QPainter painter(&pix);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);

    QFont font(checklistMarkerFontFamily());
    font.setPointSize(15);
    painter.setFont(font);
    painter.setPen(QApplication::palette().color(QPalette::ButtonText));
    QRect textRect = pix.rect().adjusted(0, -2, 0, -2);
    painter.drawText(textRect, Qt::AlignCenter, QString(checklistCheckedChar()));
    painter.end();

    return QIcon(pix);
}

QIcon NoteWidget::codeBlockButtonIcon() const
{
    QPixmap pix(20, 20);
    pix.fill(Qt::transparent);

    QPainter painter(&pix);
    painter.setRenderHint(QPainter::TextAntialiasing, true);

    QColor color = QApplication::palette().color(QPalette::ButtonText);
    painter.setPen(color);

    QFont font(codeBlockFontFamily());
    font.setPixelSize(14);
    font.setBold(true);
    painter.setFont(font);
    painter.drawText(pix.rect().adjusted(0, 1, 0, 0), Qt::AlignCenter, QStringLiteral("<>"));
    painter.end();

    return QIcon(pix);
}

QIcon NoteWidget::horizontalRuleButtonIcon() const
{
    QPixmap pix(20, 20);
    pix.fill(Qt::transparent);

    QPainter painter(&pix);
    painter.setRenderHint(QPainter::Antialiasing, false);

    QPen pen(QApplication::palette().color(QPalette::ButtonText));
    pen.setWidth(1);
    pen.setCosmetic(true);
    painter.setPen(pen);
    painter.drawLine(2, 10, 17, 10);
    painter.end();

    return QIcon(pix);
}

bool NoteWidget::parseRichText(QDomDocument &doc, const QString &html)
{
    // 默认 DOM 解析会丢弃相邻图片之间的纯空格。先保留空白，再清理源码缩进换行。
    QXmlInputSource source;
    source.setData(html);
    QXmlSimpleReader reader;
    reader.setFeature(QStringLiteral("http://xml.org/sax/features/namespaces"), false);
    reader.setFeature(QStringLiteral("http://trolltech.com/xml/features/report-whitespace-only-CharData"), true);
    if (!doc.setContent(&source, &reader))
        return false;

    removeRichTextSourceWhitespace(doc);
    return true;
}

void NoteWidget::removeRichTextSourceWhitespace(QDomNode node)
{
    // Qt 的 DOM 缩进换行会被 QTextEdit 当作 pre-wrap 文本显示，待办项内联 span 会因此重开后分行。
    QDomNode child = node.firstChild();
    while (!child.isNull())
    {
        QDomNode next = child.nextSibling();
        if (child.isText())
        {
            QString value = child.nodeValue();
            if (value.contains(QLatin1Char('\n')) && value.trimmed().isEmpty())
            {
                node.removeChild(child);
            }
        }
        else
        {
            removeRichTextSourceWhitespace(child);
        }
        child = next;
    }
}

QString NoteWidget::removeInvalidRichTextChars(const QString& text) const
{
    QString cleaned;
    cleaned.reserve(text.size());

    for (int i = 0; i < text.size(); i++)
    {
        const QChar ch = text.at(i);
        const ushort u = ch.unicode();

        if (u == 0x9 || u == 0xA || u == 0xD || u >= 0x20)
        {
            cleaned.append(ch);
        }
    }

    return cleaned;
}

QUrl NoteWidget::originalImageResourceUrl(const QString &name) const
{
    QUrl url(name);
    url.setFragment(QStringLiteral("cutex-original"));
    return url;
}

QImage NoteWidget::imageResource(QTextDocument *document, const QString &name) const
{
    QImage image = document->resource(QTextDocument::ImageResource, originalImageResourceUrl(name)).value<QImage>();

    if (image.isNull())
        image = document->resource(QTextDocument::ImageResource, QUrl(name)).value<QImage>();

    return image;
}

NoteWidget::NoteWidget(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::NoteWidget)
{
    ui->setupUi(this);
    m_textEdit = new RichTextEdit(this);
    buildToolbar();
    m_tableShortcut = new QShortcut(m_textEdit);
    m_checklistShortcut = new QShortcut(m_textEdit);
    m_codeBlockShortcut = new QShortcut(m_textEdit);
    m_horizontalRuleShortcut = new QShortcut(m_textEdit);
    m_tableShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    m_checklistShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    m_codeBlockShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    m_horizontalRuleShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(m_tableShortcut, SIGNAL(activated()), this, SIGNAL(sigInsertTableRequested()));
    connect(m_checklistShortcut, SIGNAL(activated()), this, SLOT(sltInsertChecklist()));
    connect(m_codeBlockShortcut, SIGNAL(activated()), this, SLOT(sltInsertCodeBlock()));
    connect(m_horizontalRuleShortcut, SIGNAL(activated()), this, SLOT(sltInsertHorizontalRule()));

    m_textChanged = false;

    m_typingTimer = new QTimer( this );
    m_typingTimer->setSingleShot( true );
    connect(m_typingTimer, SIGNAL(timeout()),this, SLOT(sltFilterEntries()));

    connect(m_textEdit,SIGNAL(textChanged()),this,SLOT(sltTextChanged()));

    syncToolbar();
}

NoteWidget::NoteWidget(QWidget *parent,QString noteName, QString fileName, QFont font,
                       QColor penColor, QColor paperColor) :
    NoteWidget(parent, noteName, QString(), fileName, font, penColor, paperColor)
{
}

NoteWidget::NoteWidget(QWidget *parent,QString noteName, QString groupName, QString fileName, QFont font,
                       QColor penColor, QColor paperColor) :
    QWidget(parent),
    ui(new Ui::NoteWidget)
{
    ui->setupUi(this);

    m_textChanged = false;

    m_textEdit = new RichTextEdit(this);
    buildToolbar();
    m_tableShortcut = new QShortcut(m_textEdit);
    m_checklistShortcut = new QShortcut(m_textEdit);
    m_codeBlockShortcut = new QShortcut(m_textEdit);
    m_horizontalRuleShortcut = new QShortcut(m_textEdit);
    m_tableShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    m_checklistShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    m_codeBlockShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    m_horizontalRuleShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(m_tableShortcut, SIGNAL(activated()), this, SIGNAL(sigInsertTableRequested()));
    connect(m_checklistShortcut, SIGNAL(activated()), this, SLOT(sltInsertChecklist()));
    connect(m_codeBlockShortcut, SIGNAL(activated()), this, SLOT(sltInsertCodeBlock()));
    connect(m_horizontalRuleShortcut, SIGNAL(activated()), this, SLOT(sltInsertHorizontalRule()));

    m_noteName = noteName;
    m_group = groupName;
    m_penColor = penColor;
    m_paperColor = paperColor;

    setTextFont(font);
    setFile(fileName);

    // 新便签套用全局默认笔色/纸色；已有便签的样式由 load() 从内容还原。
    if (isEmpty())
    {
        if (penColor.isValid()) setPenColor(penColor);
        if (paperColor.isValid()) setPaperColor(paperColor);
    }

    m_typingTimer = new QTimer( this );
    m_typingTimer->setSingleShot( true );
    connect(m_typingTimer, SIGNAL(timeout()),this, SLOT(sltFilterEntries()));

    connect(m_textEdit,SIGNAL(textChanged()),this,SLOT(sltTextChanged()));

    syncToolbar();
}

NoteWidget::~NoteWidget()
{
    if (!isEmpty())
    {
        if (m_textChanged)
            save();
    }
    else
    {
        QFile::remove(m_filePath);
    }

    delete ui;
}

void NoteWidget::setEditorShortcuts(const QString& tableShortcut, const QString& checklistShortcut,
                                    const QString& codeBlockShortcut, const QString& horizontalRuleShortcut)
{
    if (m_tableShortcut)
    {
        m_tableShortcut->setKey(QKeySequence(tableShortcut));
    }
    if (m_checklistShortcut)
    {
        m_checklistShortcut->setKey(QKeySequence(checklistShortcut));
    }
    if (m_codeBlockShortcut)
    {
        m_codeBlockShortcut->setKey(QKeySequence(codeBlockShortcut));
    }
    if (m_horizontalRuleShortcut)
    {
        m_horizontalRuleShortcut->setKey(QKeySequence(horizontalRuleShortcut));
    }
}

void NoteWidget::buildToolbar()
{
    QWidget* bar = new QWidget(this);
    QHBoxLayout* h = new QHBoxLayout(bar);
    h->setContentsMargins(4, 4, 4, 4);
    h->setSpacing(6);

    m_fontCombo = new QFontComboBox(bar);
    m_fontCombo->setMaximumWidth(150);
    m_fontCombo->setFixedHeight(26);
    m_fontCombo->setToolTip(tr("字体（整篇）"));

    m_sizeSpin = new QSpinBox(bar);
    m_sizeSpin->setRange(6, 96);
    m_sizeSpin->setMaximumWidth(56);
    m_sizeSpin->setFixedHeight(27);
    m_sizeSpin->setToolTip(tr("字号（整篇）"));

    m_boldBtn = new QToolButton(bar);
    m_boldBtn->setText(tr("B"));
    m_boldBtn->setCheckable(true);
    m_boldBtn->setFixedSize(26, 26);
    QFont boldFont = m_boldBtn->font();
    boldFont.setBold(true);
    m_boldBtn->setFont(boldFont);
    m_boldBtn->setToolTip(tr("加粗（整篇）"));

    m_tableBtn = new QToolButton(bar);
    m_tableBtn->setFixedSize(30, 26);
    m_tableBtn->setToolButtonStyle(Qt::ToolButtonIconOnly);
    m_tableBtn->setIcon(tableButtonIcon());
    m_tableBtn->setIconSize(QSize(20, 20));
    m_tableBtn->setToolTip(tr("插入表格"));

    m_checklistBtn = new QToolButton(bar);
    m_checklistBtn->setFixedSize(30, 26);
    m_checklistBtn->setToolButtonStyle(Qt::ToolButtonIconOnly);
    m_checklistBtn->setIcon(checklistButtonIcon());
    m_checklistBtn->setIconSize(QSize(20, 20));
    m_checklistBtn->setToolTip(tr("插入待办项"));

    m_codeBlockBtn = new QToolButton(bar);
    m_codeBlockBtn->setFixedSize(30, 26);
    m_codeBlockBtn->setToolButtonStyle(Qt::ToolButtonIconOnly);
    m_codeBlockBtn->setIcon(codeBlockButtonIcon());
    m_codeBlockBtn->setIconSize(QSize(20, 20));
    m_codeBlockBtn->setToolTip(tr("插入代码块"));

    m_horizontalRuleBtn = new QToolButton(bar);
    m_horizontalRuleBtn->setFixedSize(30, 26);
    m_horizontalRuleBtn->setToolButtonStyle(Qt::ToolButtonIconOnly);
    m_horizontalRuleBtn->setIcon(horizontalRuleButtonIcon());
    m_horizontalRuleBtn->setIconSize(QSize(20, 20));
    m_horizontalRuleBtn->setToolTip(tr("插入分割线"));

    m_penBtn = new QToolButton(bar);
    m_penBtn->setFixedSize(26, 26);
    m_penBtn->setToolButtonStyle(Qt::ToolButtonIconOnly);
    m_penBtn->setIconSize(QSize(16, 16));
    m_penBtn->setToolTip(tr("文字颜色（整篇）"));

    m_paperBtn = new QToolButton(bar);
    m_paperBtn->setFixedSize(26, 26);
    m_paperBtn->setToolButtonStyle(Qt::ToolButtonIconOnly);
    m_paperBtn->setIconSize(QSize(16, 16));
    m_paperBtn->setToolTip(tr("背景颜色（整篇）"));

    h->addWidget(m_fontCombo);
    h->addWidget(m_sizeSpin);
    h->addWidget(m_boldBtn);
    h->addWidget(m_penBtn);
    h->addWidget(m_paperBtn);
    h->addWidget(m_tableBtn);
    h->addWidget(m_checklistBtn);
    h->addWidget(m_codeBlockBtn);
    h->addWidget(m_horizontalRuleBtn);
    h->addStretch(1);

    m_textEdit->setFrameShape(QFrame::NoFrame);
    // 只保留一个舒服的正文内边距，不破坏扁平感
    m_textEdit->document()->setDocumentMargin(12);

    ui->verticalLayout->addWidget(bar);
    ui->verticalLayout->addWidget(m_textEdit);

    connect(m_fontCombo, SIGNAL(currentFontChanged(QFont)), this, SLOT(sltFontFamilyChanged(QFont)));
    connect(m_sizeSpin, SIGNAL(valueChanged(int)), this, SLOT(sltFontSizeChanged(int)));
    connect(m_boldBtn, SIGNAL(toggled(bool)), this, SLOT(sltBoldToggled(bool)));
    connect(m_tableBtn, SIGNAL(clicked()), this, SIGNAL(sigInsertTableRequested()));
    connect(m_checklistBtn, SIGNAL(clicked()), this, SLOT(sltInsertChecklist()));
    connect(m_codeBlockBtn, SIGNAL(clicked()), this, SLOT(sltInsertCodeBlock()));
    connect(m_horizontalRuleBtn, SIGNAL(clicked()), this, SLOT(sltInsertHorizontalRule()));
    connect(m_penBtn, SIGNAL(clicked()), this, SLOT(sltPickPenColor()));
    connect(m_paperBtn, SIGNAL(clicked()), this, SLOT(sltPickPaperColor()));
    connect(m_textEdit, SIGNAL(cursorPositionChanged()), this, SLOT(sltUpdateStructureButtons()));
    connect(m_textEdit, SIGNAL(selectionChanged()), this, SLOT(sltUpdateStructureButtons()));
}

void NoteWidget::sltFilterEntries()
{
    if (m_textChanged && !isEmpty())
        save();
}

void NoteWidget::sltTextChanged()
{
    m_textChanged = true;
    m_typingTimer->start( 10000 );
}

void NoteWidget::sltFontFamilyChanged(const QFont& font)
{
    // 同步控件默认字体，避免后续输入仍沿用旧的 document/default format。
    QFont baseFont = m_textEdit->font();
    baseFont.setFamily(font.family());
    m_textEdit->setFont(baseFont);
    m_textEdit->document()->setDefaultFont(baseFont);

    QTextCharFormat fmt;
    // Qt 可能保留旧的 font-family 列表，必须覆盖列表本身，否则正文下拉字体不一定生效。
    setTextCharFormatFontFamily(fmt, font.family());
    applyCharFormatToWholeNote(fmt);
    m_textEdit->setFocus();
}

void NoteWidget::sltFontSizeChanged(int size)
{
    if (size <= 0)
    {
        return;
    }

    // 同步控件默认字体，避免改变整篇字号后新输入仍使用旧字号。
    QFont baseFont = m_textEdit->font();
    baseFont.setPointSize(size);
    m_textEdit->setFont(baseFont);
    m_textEdit->document()->setDefaultFont(baseFont);

    QTextCharFormat fmt;
    fmt.setFontPointSize(size);
    applyCharFormatToWholeNote(fmt);
}

void NoteWidget::sltBoldToggled(bool bold)
{
    // 同步控件默认字体，避免改变整篇粗体后新输入状态不一致。
    QFont baseFont = m_textEdit->font();
    baseFont.setBold(bold);
    m_textEdit->setFont(baseFont);
    m_textEdit->document()->setDefaultFont(baseFont);

    QTextCharFormat fmt;
    fmt.setFontWeight(bold ? QFont::Bold : QFont::Normal);
    applyCharFormatToWholeNote(fmt);
    m_textEdit->setFocus();
}

void NoteWidget::sltInsertChecklist()
{
    if (m_textEdit->selectionTouchesCodeBlock())
    {
        return;
    }

    QTextCursor cursor = m_textEdit->textCursor();
    QTextDocument* doc = m_textEdit->document();
    const QString prefix = checklistPrefix(false);
    const int prefixSize = prefix.size();
    int cursorPos = cursor.position();
    int cursorAnchor = cursor.anchor();

    int startPos = cursor.selectionStart();
    int endPos = cursor.selectionEnd();
    if (cursor.hasSelection() && endPos > startPos)
    {
        endPos--;
    }

    QTextBlock startBlock = doc->findBlock(startPos);
    QTextBlock endBlock = doc->findBlock(endPos);
    if (!startBlock.isValid() || !endBlock.isValid())
    {
        return;
    }

    QVector<int> blockPositions;
    for (QTextBlock block = startBlock; block.isValid(); block = block.next())
    {
        blockPositions.append(block.position());
        if (block == endBlock)
        {
            break;
        }
    }

    // 反向插入，避免前面的 block 插入前缀后影响后续 block 的原始位置。
    cursor.beginEditBlock();

    QVector<int> insertedPositions;
    for (int i = blockPositions.count() - 1; i >= 0; --i)
    {
        QTextBlock block = doc->findBlock(blockPositions.at(i));
        QString text = block.text();
        if (textHasChecklistPrefix(text))
        {
            continue;
        }

        QTextCursor blockCursor(doc);
        blockCursor.setPosition(blockPositions.at(i));
        blockCursor.movePosition(QTextCursor::StartOfBlock);
        blockCursor.insertText(prefix);
        insertedPositions.append(blockPositions.at(i));
    }

    cursor.endEditBlock();
    m_textEdit->refreshChecklistFormats();

    // 插入前缀后还原原来的光标/选区位置，否则批量插入待办会把选区跳乱。
    auto adjustedPosition = [&insertedPositions, prefixSize](int oldPos) {
        int newPos = oldPos;
        for (int i = 0; i < insertedPositions.count(); ++i)
        {
            if (insertedPositions.at(i) <= oldPos)
            {
                newPos += prefixSize;
            }
        }
        return newPos;
    };

    QTextCursor restore(doc);
    restore.setPosition(adjustedPosition(cursorAnchor));
    restore.setPosition(adjustedPosition(cursorPos), QTextCursor::KeepAnchor);
    m_textEdit->setTextCursor(restore);
    m_textEdit->setFocus();
}

void NoteWidget::sltInsertCodeBlock()
{
    QTextCursor cursor = m_textEdit->textCursor();
    QTextBlockFormat bodyBlockFormat = cursor.blockFormat();
    QTextCharFormat bodyFormat = cursor.charFormat();
    QFont bodyFont = m_textEdit->font();
    bodyFormat.setFont(bodyFont);
    setTextCharFormatFontFamily(bodyFormat, bodyFont.family());
    bodyFormat.setFontStrikeOut(false);
    if (m_penColor.isValid())
    {
        bodyFormat.setForeground(m_penColor);
    }

    QString selectedText;
    if (cursor.hasSelection())
    {
        selectedText = cursor.selectedText();
        selectedText.replace(QChar::ParagraphSeparator, QLatin1Char('\n'));
        selectedText.replace(QChar::LineSeparator, QLatin1Char('\n'));
    }

    QTextTableFormat tableFormat;
    tableFormat.setWidth(QTextLength(QTextLength::PercentageLength, 80));
    tableFormat.setBorder(1);
    tableFormat.setBorderBrush(codeBlockBorderColor());
    tableFormat.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
    tableFormat.setCellPadding(8);
    tableFormat.setCellSpacing(0);
    tableFormat.setBackground(codeBlockBackgroundColor());

    QTextCharFormat codeFormat;
    QFont codeFont(codeBlockFontFamily());
    codeFont.setStyleHint(QFont::Monospace);
    if (m_sizeSpin->value() > 0)
    {
        codeFont.setPointSize(m_sizeSpin->value());
    }
    codeFont.setBold(false);
    codeFormat.setFont(codeFont);
    setTextCharFormatFontFamily(codeFormat, codeFont.family());
    codeFormat.setFontWeight(QFont::Normal);
    codeFormat.setFontStrikeOut(false);

    cursor.beginEditBlock();
    if (cursor.hasSelection())
    {
        cursor.removeSelectedText();
    }

    // 第一版代码块直接用 1x1 表格承载，尽量复用 QTextEdit 的 HTML 保存/加载能力。
    QTextTable* table = cursor.insertTable(1, 1, tableFormat);
    QTextCursor cellCursor = table->cellAt(0, 0).firstCursorPosition();
    if (!selectedText.isEmpty())
    {
        cellCursor.insertText(selectedText, codeFormat);
    }
    cellCursor.mergeCharFormat(codeFormat);

    // 表格后显式放一个正文格式段落，避免鼠标点到代码块下方时继续继承 Consolas。
    QTextCursor afterTable(m_textEdit->document());
    int afterPos = qMin(table->lastPosition() + 1, m_textEdit->document()->characterCount() - 1);
    afterTable.setPosition(afterPos);
    afterTable.insertBlock(bodyBlockFormat, bodyFormat);
    afterTable.setCharFormat(bodyFormat);
    cursor.endEditBlock();

    m_textEdit->setTextCursor(cellCursor);
    m_textEdit->setFocus();
}

void NoteWidget::sltInsertHorizontalRule()
{
    if (!m_textEdit->canInsertHorizontalRule())
    {
        return;
    }

    QTextCursor cursor = m_textEdit->textCursor();
    QTextBlockFormat bodyBlockFormat = cursor.blockFormat();
    bodyBlockFormat.clearProperty(QTextFormat::BlockTrailingHorizontalRulerWidth);

    QTextCharFormat bodyFormat = cursor.charFormat();
    QFont bodyFont = m_textEdit->font();
    bodyFormat.setFont(bodyFont);
    setTextCharFormatFontFamily(bodyFormat, bodyFont.family());
    bodyFormat.setFontStrikeOut(false);
    if (m_penColor.isValid())
    {
        bodyFormat.setForeground(m_penColor);
    }

    // Qt 会把该块格式稳定保存为 <hr>，下一段必须清除属性，避免正文继续生成分割线。
    QTextBlockFormat ruleFormat = bodyBlockFormat;
    ruleFormat.setProperty(QTextFormat::BlockTrailingHorizontalRulerWidth,
                           QTextLength(QTextLength::PercentageLength, 100));

    cursor.beginEditBlock();
    cursor.movePosition(QTextCursor::StartOfBlock);
    cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
    cursor.removeSelectedText();
    cursor.setBlockFormat(ruleFormat);
    cursor.movePosition(QTextCursor::EndOfBlock);
    cursor.insertBlock(bodyBlockFormat, bodyFormat);
    cursor.endEditBlock();

    m_textEdit->setTextCursor(cursor);
    m_textEdit->setFocus();
}

void NoteWidget::sltUpdateStructureButtons()
{
    bool touchesCodeBlock = m_textEdit->selectionTouchesCodeBlock();
    m_checklistBtn->setEnabled(!touchesCodeBlock);
    m_horizontalRuleBtn->setEnabled(m_textEdit->canInsertHorizontalRule());
}

void NoteWidget::sltPickPenColor()
{
    QColor init = m_penColor.isValid() ? m_penColor : QColor(Qt::black);
    QColor color = QColorDialog::getColor(init, this, tr("文字颜色"));
    if (color.isValid())
    {
        setPenColor(color);
    }
}

void NoteWidget::sltPickPaperColor()
{
    QColor init = m_paperColor.isValid() ? m_paperColor : QColor(Qt::white);
    QColor color = QColorDialog::getColor(init, this, tr("背景颜色"));
    if (color.isValid())
    {
        setPaperColor(color);
    }
}

void NoteWidget::applyCharFormatToWholeNote(const QTextCharFormat& fmt)
{
    QTextCursor cursor = m_textEdit->textCursor();
    int pos = cursor.position();
    int anchor = cursor.anchor();

    QTextCursor all = m_textEdit->textCursor();
    all.select(QTextCursor::Document);
    all.mergeCharFormat(fmt);
    // 同时合并块级字符格式，覆盖空段落，否则在空段落里新输入会沿用旧格式（如粗体取消不掉）。
    all.mergeBlockCharFormat(fmt);

    QTextCursor restore = m_textEdit->textCursor();
    restore.setPosition(anchor);
    restore.setPosition(pos, QTextCursor::KeepAnchor);
    m_textEdit->setTextCursor(restore);

    // 让后续输入也沿用该格式。
    m_textEdit->mergeCurrentCharFormat(fmt);
    m_textEdit->refreshChecklistFormats();
    m_textEdit->refreshCodeBlockFormats();

    // 整篇格式变化后强制重排并重绘，否则可能出现“文字消失、需缩放窗口才刷新”的问题。
    QTextDocument* doc = m_textEdit->document();
    doc->markContentsDirty(0, doc->characterCount());
    m_textEdit->viewport()->update();
}

bool NoteWidget::load()
{
    if (m_filePath.isEmpty())
    {
        return false;
    }

    QFile file(m_filePath);
    if (!file.open(QIODevice::ReadOnly))
    {
        return false;
    }
    QString fileContent = removeInvalidRichTextChars(QString::fromUtf8(file.readAll()));
    file.close();

    QDomDocument doc;
    if (!parseRichText(doc, fileContent))
    {
        m_textEdit->setHtml(fileContent);
        m_textEdit->refreshImageResources();
        m_textEdit->refreshChecklistFormats();
        m_textEdit->refreshCodeBlockFormats();
        return true;
    }

    QDomNodeList imgNodeList = doc.elementsByTagName("img");
    for (int i = 0; i < imgNodeList.count(); i++)
    {
        QDomNode node = imgNodeList.at(i);
        QDomElement imgEle = node.toElement();
        QString imgBase64Data = imgEle.attribute("src").mid(sizeof("data:image/png;base64,") - 1);

        QByteArray array = QByteArray::fromBase64(imgBase64Data.toLatin1());

        QImage image;
        image.loadFromData(array,"png");

        QCryptographicHash Hash(QCryptographicHash::Sha1);   //此处采用Sha1,若有不同可自行选择
        Hash.addData(array);
        QByteArray HASH1 = Hash.result();
        QString fileHash = HASH1.toHex();

        QString url = "image://" + fileHash + ".png";

        m_textEdit->document()->addResource(QTextDocument::ImageResource, QUrl(url), image);

        imgEle.setAttribute("src",url);
    }

    QString content = doc.toString(-1);
    m_textEdit->setHtml(content);
    restoreNoteFont(doc);

    // setHtml() 会把光标的输入颜色重置为黑色，即使正文片段仍保留原来的颜色。
    // 从已保存的正文格式恢复输入颜色，避免重开后工具栏和后续输入变黑。
    bool penRestored = false;
    for (QTextBlock block = m_textEdit->document()->begin(); block.isValid() && !penRestored; block = block.next())
    {
        for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it)
        {
            QTextFragment fragment = it.fragment();
            if (!fragment.isValid() || fragment.text().isEmpty() ||
                !fragment.charFormat().hasProperty(QTextFormat::ForegroundBrush))
            {
                continue;
            }

            QColor color = fragment.charFormat().foreground().color();
            if (color.isValid())
            {
                QTextCharFormat format;
                format.setForeground(color);
                m_textEdit->mergeCurrentCharFormat(format);
                penRestored = true;
            }
            if (penRestored)
            {
                break;
            }
        }
    }

    m_textEdit->refreshImageResources();
    m_textEdit->refreshChecklistFormats();
    m_textEdit->refreshCodeBlockFormats();

    // 还原该便签保存的纸色（body bgcolor）到编辑器调色板。
    QDomNodeList bodyNodeList = doc.elementsByTagName("body");
    if (!bodyNodeList.isEmpty())
    {
        QString bg = bodyNodeList.at(0).toElement().attribute("bgcolor");
        QColor paper(bg);
        if (paper.isValid())
        {
            QPalette palette = m_textEdit->palette();
            palette.setColor(QPalette::Base, paper);
            m_textEdit->setPalette(palette);
            m_paperColor = paper;
        }
    }

    return true;
}

void NoteWidget::restoreNoteFont(const QDomDocument& doc)
{
    QDomNodeList bodyNodeList = doc.elementsByTagName("body");
    if (bodyNodeList.isEmpty())
    {
        return;
    }

    QString style = bodyNodeList.at(0).toElement().attribute("style");
    if (style.isEmpty())
    {
        return;
    }

    // 让 Qt 自己解析保存时生成的 body CSS，避免手工拆解带引号的字体名。
    QTextDocument styleDocument;
    styleDocument.setDefaultFont(m_textEdit->font());
    styleDocument.setHtml(QStringLiteral("<html><body style=\"%1\">x</body></html>")
                          .arg(style.toHtmlEscaped()));

    QTextCursor cursor(&styleDocument);
    cursor.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
    QFont font = cursor.charFormat().font();
    if (font.family().isEmpty())
    {
        return;
    }

    // 已有笔记的正文样式优先于全局设置；这里只同步编辑器基准和工具栏，不改正文格式。
    m_textEdit->setFont(font);
    m_textEdit->document()->setDefaultFont(font);
    m_textEdit->setCurrentFont(font);
}

bool NoteWidget::save()
{
    if (m_filePath.isEmpty() || !writeFile(m_filePath, htmlContent()))
        return false;

    m_textChanged = false;
    return true;
}

QByteArray NoteWidget::htmlContent()
{
    QString fileContent = removeInvalidRichTextChars(m_textEdit->toHtml());

    QDomDocument doc;
    QByteArray contentArray;
    if (parseRichText(doc, fileContent))
    {
        QDomNodeList imgNodeList = doc.elementsByTagName("img");
        for (int i = 0; i < imgNodeList.count(); i++)
        {
            QDomNode node = imgNodeList.at(i);
            QDomElement imgEle = node.toElement();
            QString imgUrl = imgEle.attribute("src");
            QImage image = imageResource(m_textEdit->document(), imgUrl);

            QByteArray array;
            QBuffer buffer(&array);
            buffer.open(QIODevice::WriteOnly);
            image.save(&buffer,"png");
            QString imageBase64 = array.toBase64();

            imgEle.setAttribute("src","data:image/png;base64," + imageBase64);
        }

        contentArray = doc.toByteArray(-1);
    }
    else
    {
        contentArray = fileContent.toUtf8();
    }

    return contentArray;
}

bool NoteWidget::writeFile(const QString &filePath, const QByteArray &content)
{
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly) || file.write(content) != content.size())
        return false;

    // Qt 5.11 下缓冲写入可能在 flush 时才报告短写，失败时不能提交临时文件。
    return file.flush() && file.commit();
}

bool NoteWidget::setFile(QString &fileName)
{
    setObjectName(m_group.isEmpty() ? fileName : (m_group + QLatin1Char('/') + fileName));
    QDir().mkpath(groupPath(m_noteName, m_group));
    m_filePath = noteFilePath(m_noteName, m_group, fileName);
    if (!QFile::exists(m_filePath))
    {
        return save();
    }
    else
    {
        return load();
    }
}

bool NoteWidget::rename(QString &newName)
{
    QString newFilePath = noteFilePath(m_noteName, m_group, newName);
    if (QFile::exists(m_filePath) && !QFile::rename(m_filePath,newFilePath))
    {
        return false;
    }

    setObjectName(m_group.isEmpty() ? newName : (m_group + QLatin1Char('/') + newName));
    m_filePath = newFilePath;

    return true;
}

bool NoteWidget::find(QString &text, QTextDocument::FindFlags flags)
{
    if(!m_textEdit->find(text,flags))
    {
        if (flags & QTextDocument::FindBackward)
        {
            m_textEdit->moveCursor(QTextCursor::End);
        }
        else
        {
            m_textEdit->moveCursor(QTextCursor::Start);
        }

        if (!m_textEdit->find(text,flags))
        {
            return false;
        }
    }

    QPalette palette = m_textEdit->palette();
    palette.setColor(QPalette::Highlight,palette.color(QPalette::Active,QPalette::Highlight));
    m_textEdit->setPalette(palette);

    return true;
}

bool NoteWidget::save(QString& filePath, int type)
{
    return writeFile(filePath, type ? m_textEdit->toPlainText().toUtf8() : htmlContent());
}

void NoteWidget::setTextFont(QFont &font)
{
    m_textEdit->setFont(font);
    m_textEdit->setCurrentFont(font);

    QSettings setting(settingsFile(),QSettings::IniFormat,this);
    int tabWidth = setting.value("tab_width",4).toInt();
    setTabWidth(tabWidth);
}

void NoteWidget::setPenColor(const QColor& color)
{
    if (!color.isValid())
    {
        return;
    }

    m_penColor = color;

    QTextCharFormat fmt;
    fmt.setForeground(color);
    applyCharFormatToWholeNote(fmt);

    updateColorButton(m_penBtn, color, false);
}

void NoteWidget::setPaperColor(const QColor& color)
{
    if (!color.isValid())
    {
        return;
    }

    m_paperColor = color;

    QPalette palette = m_textEdit->palette();
    palette.setColor(QPalette::Base, color);
    m_textEdit->setPalette(palette);

    writePaperToHtml(color);
    updateColorButton(m_paperBtn, color, true);

    m_textChanged = true;
}

void NoteWidget::writePaperToHtml(const QColor& color)
{
    QString fileContent = removeInvalidRichTextChars(m_textEdit->toHtml());

    QDomDocument doc;
    if (!parseRichText(doc, fileContent))
    {
        return;
    }

    QDomNodeList bodyNodeList = doc.elementsByTagName("body");
    if (bodyNodeList.isEmpty())
    {
        return;
    }

    QDomElement bodyEle = bodyNodeList.at(0).toElement();
    bodyEle.setAttribute("bgcolor", color.name());

    m_textEdit->setHtml(doc.toString(-1));
    m_textEdit->refreshImageResources();
    m_textEdit->refreshChecklistFormats();
    m_textEdit->refreshCodeBlockFormats();
}

void NoteWidget::syncToolbar()
{
    QFont f = m_textEdit->font();

    m_fontCombo->blockSignals(true);
    m_sizeSpin->blockSignals(true);
    m_fontCombo->setCurrentFont(f);
    int pt = f.pointSize();
    if (pt <= 0)
    {
        pt = QFontInfo(f).pointSize();
    }
    m_sizeSpin->setValue(pt);
    m_fontCombo->blockSignals(false);
    m_sizeSpin->blockSignals(false);

    m_boldBtn->blockSignals(true);
    m_boldBtn->setChecked(f.bold());
    m_boldBtn->blockSignals(false);

    QColor pen = m_textEdit->textColor();
    if (pen.isValid())
    {
        m_penColor = pen;
    }
    QColor paper = m_textEdit->palette().color(QPalette::Base);
    if (paper.isValid())
    {
        m_paperColor = paper;
    }
    updateColorButton(m_penBtn, m_penColor, false);
    updateColorButton(m_paperBtn, m_paperColor, true);
    sltUpdateStructureButtons();
}

void NoteWidget::updateColorButton(QToolButton* button, const QColor& color, bool isBackground)
{
    const int size = 16;
    QPixmap pix(size, size);
    pix.fill(Qt::transparent);

    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    const QColor swatch = color.isValid() ? color : QColor(Qt::white);

    QFont f = button->font();
    f.setPixelSize(11);
    f.setBold(true);
    p.setFont(f);

    if (isBackground)
    {
        // 背景色：实心色块上压一个对比色的“A”，色块颜色实时反映当前背景色。
        const QRectF block(0.5, 0.5, size - 1, size - 1);
        p.fillRect(block, swatch);
        p.setPen(QColor(180, 180, 180));
        p.drawRect(block);
        // 依据色块亮度选黑/白字，保证“A”始终可读。
        const int lum = (swatch.red() * 299 + swatch.green() * 587 + swatch.blue() * 114) / 1000;
        p.setPen(lum > 128 ? QColor(Qt::black) : QColor(Qt::white));
        p.drawText(block, Qt::AlignCenter, QStringLiteral("A"));
    }
    else
    {
        // 文字色：常规色“A” + 底部一条反映当前文字颜色的粗下划线。
        p.setPen(button->palette().color(QPalette::ButtonText));
        p.drawText(QRectF(0, 0, size, size - 4), Qt::AlignCenter, QStringLiteral("A"));
        p.fillRect(QRectF(2, size - 3, size - 4, 3), swatch);
    }

    p.end();
    button->setIcon(QIcon(pix));
}

void NoteWidget::setTabWidth(int width)
{
    QFontMetrics metrics(m_textEdit->font());
    m_textEdit->setTabStopWidth(width * metrics.width(' '));
}

bool NoteWidget::isEmpty()
{
    if (!m_textEdit->toPlainText().trimmed().isEmpty())
    {
        return false;
    }

    for (QTextBlock block = m_textEdit->document()->begin(); block.isValid(); block = block.next())
    {
        // 分割线不会出现在 toPlainText() 中，但单独一条分割线仍属于有效笔记内容。
        if (block.blockFormat().hasProperty(QTextFormat::BlockTrailingHorizontalRulerWidth))
        {
            return false;
        }
    }

    return true;
}

void NoteWidget::deletefile()
{
    if (!isEmpty())
    {
        moveToTrash(m_filePath);
    }

    m_textEdit->clear();
}

void NoteWidget::dealBackTab()
{
    m_textEdit->dealBackTab();
}

void NoteWidget::insertTable(int row, int col, int percent)
{
    QTextTableFormat xFmt;
    xFmt.setCellPadding(3);
    xFmt.setCellSpacing(0);
    xFmt.setBorder(1.0);
    xFmt.setBorderStyle(QTextTableFormat::BorderStyle_Solid);
    xFmt.setBorderBrush(QBrush(Qt::gray));
    xFmt.setWidth(QTextLength(QTextLength::PercentageLength, percent));

    m_textEdit->insertTable(row, col, xFmt);
}
