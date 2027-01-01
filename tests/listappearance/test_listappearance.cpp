// SPDX-License-Identifier: GPL-3.0-or-later
#include "widgets/appicon.h"
#include "preferences/fontstyle.h"
#include "preferences/languagechoices.h"
#include "preferences/pages/languagefontspage.h"
#include <QCheckBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QDialogButtonBox>
#include <QPushButton>
#include <QTreeWidget>
#include <QHBoxLayout>
#include <QTabWidget>
#include <QStyleOptionComboBox>
#include <QTextDocument>
#include <QTextCursor>
#include "widgets/delegatewithoutfocus.h"
#include "widgets/listappearance.h"
#include <QPainter>
#include <QStandardItemModel>
#include <QTreeView>
#include <QtTest>

class ListAppearanceTest : public QObject
{
  Q_OBJECT
private slots:
  void initTestCase()
  {
    QApplication::setStyle("Fusion");
    qApp->setStyleSheet("#feedsView_::item, #newsView_::item {min-height: 20px;}");
  }

  void fontStyles()
  {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString file = dir.filePath("fonts.ini");
    QFont base("Sans Serif", 11);
    QFont light = base;
    light.setWeight(QFont::Light);
    QVERIFY(!FontStyle::matches(base, light));
    QFont italic = base;
    italic.setItalic(true);
    QVERIFY(!FontStyle::matches(base, italic));
    light.setItalic(true);
    light.setStyleName("Light Italic");
    QVERIFY(!FontStyle::matches(base, light));
    {
      QSettings settings(file, QSettings::IniFormat);
      settings.setValue("style", FontStyle::attributes(light));
    }
    QSettings settings(file, QSettings::IniFormat);
    const auto style = settings.value("style").toStringList();
    QCOMPARE(style.value(0), QString("Light"));
    QFont restored = base;
    FontStyle::apply(restored, style);
    QVERIFY(FontStyle::matches(restored, light));
    const QFont unread = FontStyle::unread(restored);
    QVERIFY(unread.bold() && unread.italic() && unread.styleName().isEmpty());
    QCOMPARE(restored.weight(), QFont::Light);
    FontStyle::apply(restored, {});
    QVERIFY(FontStyle::matches(restored, light));
  }

  void languageRules()
  {
    using namespace LanguageFonts;
    QFont font("Example", 13);
    font.setWeight(QFont::Light);
    font.setItalic(true);
    Rules rules;
    rules["ja"][Title] = font;
    rules["zh-hans"][Text] = font;
    rules["zh-hant"][List] = font;
    rules["zh"][Title] = font;
    rules["zh-tw"][Title] = font;
    QCOMPARE(match(rules, " JA_jp "), QString("ja"));
    QCOMPARE(match(rules, "zh-Hans-CN"), QString("zh-hans"));
    QCOMPARE(match(rules, "zh-CN"), QString("zh-hans"));
    QCOMPARE(match(rules, "zh-HK"), QString("zh-hant"));
    QCOMPARE(match(rules, "zh-TW"), QString("zh-tw"));
    QCOMPARE(match(rules, "zh"), QString("zh"));
    QVERIFY(match(rules, "de").isEmpty());
    auto saved = decode(encode(rules));
    QVERIFY(saved["ja"][Title]);
    QVERIFY(!saved["ja"][List]);
    QVERIFY(FontStyle::matches(*saved["ja"][Title], font));
    rules["sr-latn"][Text] = font;
    rules["sr-cyrl"][Text] = font;
    QCOMPARE(match(rules, "sr-RS"), QString("sr-cyrl"));
    QCOMPARE(match(rules, "sr-Latn-RS"), QString("sr-latn"));
  }

  void emptyLanguageRules()
  {
    using namespace LanguageFonts;
    Rules rules;
    rules["ja"][Title] = QFont("Unavailable family", 12);
    rules["ja-jp"] = {};
    auto stored = QJsonDocument::fromJson(encode(rules)).object();
    QVERIFY(!stored.contains("ja-jp"));
    const QJsonArray empty{QJsonValue::Null, QJsonValue::Null, QJsonValue::Null};
    stored.insert("ja-jp", empty);
    stored.insert("zh-hans", empty);
    const auto restored = decode(QJsonDocument(stored).toJson());
    QCOMPARE(restored.size(), 1);
    QCOMPARE(match(restored, "ja-JP"), QString("ja"));
    const auto rule = restored.value("ja");
    QVERIFY(rule[Title]);
    QCOMPARE(rule[Title]->family(), QString("Unavailable family"));
    QVERIFY(!rule[List] && !rule[Text]);
    const QJsonObject catalog{{"zh-hans", QJsonObject{{"families", QJsonArray{"Example"}}}}};
    QVERIFY(suggestions(catalog, restored, {"example"}).contains("zh-hans"));
  }

  void languagePicker()
  {
    using namespace LanguageFonts;
    Picker picker(nullptr, {"ja-jp"});
    auto *box = picker.box;
    QCOMPARE(box->findData("ja"), 0);
    QVERIFY(box->findData("ja-jp") < 0);
    QVERIFY(box->findData("ca-es") < 0);
    QVERIFY(box->findData("ca") >= 0);
    for (const auto tag : {"zh-hans", "zh-hant", "sr-cyrl", "sr-latn"})
      QVERIFY(box->findData(tag) >= 0);
    QVERIFY(LanguageFonts::label("sr-latn") != LanguageFonts::label("sr-cyrl"));
    QVERIFY(LanguageFonts::label("zh-hans") != LanguageFonts::label("zh-hant"));
    box->setCurrentIndex(box->findData("sr-latn"));
    auto *regions = picker.findChild<QCheckBox *>();
    regions->setChecked(true);
    QCOMPARE(picker.selected(), QString("sr-latn"));
    QVERIFY(box->findData("ca-es") >= 0);
    QVERIFY(box->findData("ja-jp") >= 0);
    Picker existing(nullptr, {}, "ja-jp");
    QCOMPARE(existing.selected(), QString("ja-jp"));
  }

  void feedLanguageSizing()
  {
    QDialog dialog;
    auto *outer = new QVBoxLayout(&dialog);
    QTabWidget tabs;
    outer->addWidget(&tabs);
    tabs.addTab(new QWidget, "General");
    auto *display = new QWidget;
    auto *layout = new QHBoxLayout(display);
    layout->addWidget(new QLabel("Content language:"));
    auto *box = new LanguageFonts::FeedBox(display);
    layout->addWidget(box, 1);
    tabs.addTab(display, "Display");
    box->initialize({"zh-hant", "sr-latn-rs", "pt-br"}, "en_US", {});
    QCOMPARE(box->currentText(), QString("Automatic (English, en-US)"));
    QCOMPARE(box->toolTip(), LanguageFonts::label("en-us"));
    QVERIFY(box->itemText(box->findData("sr-latn-rs")).endsWith("sr-Latn-RS"));
    dialog.show();
    tabs.setCurrentWidget(display);
    QCoreApplication::processEvents();
    QStyleOptionComboBox option;
    option.initFrom(box);
    option.frame = box->hasFrame();
    const auto field = box->style()->subControlRect(
        QStyle::CC_ComboBox, &option, QStyle::SC_ComboBoxEditField, box);
    for (int i = 0; i < box->count(); ++i)
      QVERIFY(box->fontMetrics().horizontalAdvance(box->itemText(i)) <= field.width());
    box->setCurrentIndex(box->findData("zh-hant"));
    QCOMPARE(box->toolTip(), LanguageFonts::label("zh-hant"));
    QCOMPARE(box->currentData().toString(), QString("zh-hant"));
    box->setCurrentIndex(1);
    QVERIFY(box->toolTip().isEmpty());
  }

  void bulkLanguageBox()
  {
    LanguageFonts::FeedBox box(nullptr);
    box.initialize({"ja"}, {}, {}, true);
    QCOMPARE(box.currentIndex(), 0);
    QVERIFY(!box.currentData().isValid());
    QVERIFY(box.itemData(1).isValid());
    QVERIFY(box.itemData(1).toString().isEmpty());
    QCOMPARE(box.itemData(2).toString(), QString("default"));
    QVERIFY(box.findData("ja") > 2);
  }

  void feedLanguageBox()
  {
    LanguageFonts::FeedBox box(nullptr);
    box.initialize({"ja", "zh-hant"}, "en-US", "ca-es");
    QCOMPARE(box.currentData().toString(), QString("ca-es"));
    QCOMPARE(box.count(), 8);
    QVERIFY(box.findData("ja") > 1);
    QVERIFY(box.findData("en-us") < 0);
    auto other = [&] {
      box.setCurrentIndex(box.count() - 1);
      box.activated(box.currentIndex());
    };
    QTimer::singleShot(0, [] {
      if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget()))
        dialog->reject();
    });
    other();
    QCOMPARE(box.currentData().toString(), QString("ca-es"));
    QTimer::singleShot(0, [] {
      if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
        auto *choice = dialog->findChild<QComboBox *>();
        choice->setCurrentIndex(choice->findData("de"));
        dialog->accept();
      }
    });
    other();
    QCOMPARE(box.currentData().toString(), QString("de"));
    QCOMPARE(box.currentText(), QString("German"));
    QCOMPARE(box.toolTip(), LanguageFonts::label("de"));
    box.initialize({}, "en", {});
    QCOMPARE(box.count(), 4);
    QCOMPARE(box.currentIndex(), 0);
  }

  void suggestedFonts()
  {
    using namespace LanguageFonts;
    QFile file(QFINDTESTDATA("../../resources/embedded/language-fonts.json"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto catalog = QJsonDocument::fromJson(file.readAll()).object();
    QVERIFY(!catalog.isEmpty());
    QVERIFY(suggestions(catalog, {}, {}).isEmpty());
    const QSet<QString> installed = {"yu gothic", "microsoft yahei ui"};
    const auto offered = suggestions(catalog, {}, installed);
    QCOMPARE(offered.value("ja"), QString("Yu Gothic"));
    QCOMPARE(offered.value("zh-hans"), QString("Microsoft YaHei UI"));
    Rules existing;
    existing["ja"][List] = QFont("Other");
    QVERIFY(!suggestions(catalog, existing, installed).contains("ja"));
    QVERIFY(!available(installed, *existing["ja"][List]));
    QVERIFY(normalize("<invalid>").isEmpty());
  }

  void inlineFontSamples()
  {
    LanguageFontsPage page([](int role) { return QFont("Sans Serif", 10 + role); }, nullptr);
    page.initialize({}, {"ja"});
    bool checked = false;
    QTimer::singleShot(0, [&] {
      auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
      if (!dialog) return;
      QTimer::singleShot(0, dialog, &QDialog::reject);
      auto *sample = dialog->findChild<QLineEdit *>("fontSample");
      QVERIFY(sample);
      const auto text = QStringLiteral("<b>日本語</b> Привет");
      sample->setText(text);
      QSet<int> sizes;
      QList<QLabel *> rows;
      for (auto *row : dialog->findChildren<QLabel *>()) {
        if (row->text() != text) continue;
        QCOMPARE(row->textFormat(), Qt::PlainText);
        QVERIFY(row->toolTip().contains("Sans Serif"));
        sizes.insert(row->font().pointSize());
        rows.append(row);
      }
      QCOMPARE(rows.size(), 3);
      QVERIFY(sizes == QSet<int>({10, 11, 12}));
      sample->clear();
      for (auto *row : rows) QCOMPARE(row->text(), row->toolTip());
      checked = true;
    });
    page.findChildren<QPushButton *>().first()->click();
    QVERIFY(checked);
    QVERIFY(page.rules().isEmpty());
  }

  void languageEditor()
  {
    LanguageFontsPage page([](int role) { return QFont("Sans Serif", 10 + role); }, nullptr);
    page.initialize({}, {"ja"});
    const auto buttons = page.findChildren<QPushButton *>();
    QCOMPARE(buttons.size(), 4);
    bool emptyBlocked = false;
    bool edited = false;
    QTimer::singleShot(0, [&] {
      auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
      if (!dialog) return;
      auto *languages = dialog->findChild<QComboBox *>();
      languages->setCurrentIndex(languages->findData("ja"));
      emptyBlocked = !dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->isEnabled();
      const auto actions = dialog->findChildren<QPushButton *>();
      for (auto *action : actions)
        if (action->text() == "Apply article list font to all") action->click();
      for (auto *action : actions)
        if (action->text() == "Reset") { action->click(); break; }
      edited = dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->isEnabled();
      dialog->accept();
    });
    buttons.at(0)->click();
    QVERIFY(emptyBlocked);
    QVERIFY(edited);
    QCOMPARE(page.rules().size(), 1);
    const auto rule = page.rules().value("ja");
    QVERIFY(!rule[LanguageFonts::List]);
    QVERIFY(rule[LanguageFonts::Text]);
    QCOMPARE(rule[LanguageFonts::Text]->pointSize(), 10);
    QTimer::singleShot(0, [] {
      if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
        for (auto *action : dialog->findChildren<QPushButton *>())
          if (action->text() == "Reset") action->click();
        dialog->reject();
      }
    });
    buttons.at(1)->click();
    QVERIFY(page.rules().value("ja") == rule);
    buttons.at(2)->click();
    QVERIFY(page.rules().isEmpty());
  }

  void copyInheritedFontAlias()
  {
    using namespace LanguageFonts;
    const auto installed = families();
    QVERIFY(!installed.isEmpty());
    const QString alias = "Test article list alias";
    QFont::insertSubstitution(alias, *installed.cbegin());
    QFont inherited(alias, 11, QFont::Light, true);
    const QString resolved = QFontInfo(inherited).family();
    LanguageFontsPage page([&](int) { return inherited; }, nullptr);
    page.initialize({}, {"ja"});
    QTimer::singleShot(0, [] {
      auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
      if (!dialog) return;
      auto *languages = dialog->findChild<QComboBox *>();
      languages->setCurrentIndex(languages->findData("ja"));
      for (auto *action : dialog->findChildren<QPushButton *>())
        if (action->text() == "Apply article list font to all") action->click();
      dialog->accept();
    });
    page.findChildren<QPushButton *>().first()->click();
    QFont::removeSubstitutions(alias);
    QVERIFY(!available(installed, inherited));
    auto *row = page.findChild<QTreeWidget *>()->topLevelItem(0);
    QVERIFY(row);
    const auto rule = decode(encode(page.rules())).value("ja");
    QFont expected = inherited;
    expected.setFamily(resolved);
    for (int i = 0; i < Count; ++i) {
      QVERIFY(rule[i]);
      QVERIFY(available(installed, *rule[i]));
      QVERIFY(FontStyle::matches(*rule[i], expected));
      QVERIFY(!row->text(i+1).contains("(unavailable)"));
    }
  }

  void resetLastLanguageFont()
  {
    using namespace LanguageFonts;
    LanguageFontsPage page([](int) { return QFont("Sans Serif", 10); }, nullptr);
    Rules rules;
    rules["ja"][List] = QFont("Sans Serif", 10);
    page.initialize(rules, {});
    QTimer::singleShot(0, [] {
      auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
      if (!dialog) return;
      for (auto *action : dialog->findChildren<QPushButton *>())
        if (action->text() == "Reset") action->click();
      auto *ok = dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
      if (ok->isEnabled()) ok->click();
      else dialog->reject();
    });
    page.findChildren<QPushButton *>().at(1)->click();
    QVERIFY(page.rules().isEmpty());

    page.initialize(rules, {});
    page.show();
    auto *table = page.findChild<QTreeWidget *>();
    QTimer::singleShot(0, [] {
      auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
      if (!menu) return;
      menu->setActiveAction(menu->actions().last());
      QTest::keyClick(menu, Qt::Key_Return);
    });
    table->customContextMenuRequested(QPoint(table->columnViewportPosition(1) + 1, 1));
    QVERIFY(page.rules().isEmpty());
    QCOMPARE(table->topLevelItemCount(), 0);
  }

  void mixedLanguages()
  {
    using namespace LanguageFonts;
    QString css = "td {font-size:9pt;} .title a {font-size:10pt;}";
    QString body;
    for (int i = 1; i <= 3; ++i) {
      QString article = "<table class=\"titleTable\"><tr><td class=\"title\"><a href='x'>Heading%1</a>"
                        "<a href='y' class='unread'>Unread%1</a></td><td>Date%1</td></tr></table>"
                        "<table class=\"newsTable\"><tr><td>Body%1</td></tr></table>";
      Rule rule;
      if (i < 3) rule[Title] = QFont("Sans Serif", 11 + i, QFont::Light);
      if (i == 1) rule[Text] = QFont("Sans Serif", 16);
      styleArticle(article, css, i, rule);
      body += article.arg(i);
    }
    QTextDocument doc;
    doc.setHtml("<style>" + css + "</style>" + body);
    QCOMPARE(doc.find("Heading1").charFormat().fontPointSize(), 12.);
    QCOMPARE(doc.find("Heading2").charFormat().fontPointSize(), 13.);
    QCOMPARE(doc.find("Heading3").charFormat().fontPointSize(), 10.);
    QCOMPARE(doc.find("Unread1").charFormat().fontWeight(), int(QFont::Bold));
    QCOMPARE(doc.find("Heading1").charFormat().fontWeight(), int(QFont::Light));
    QCOMPARE(doc.find("Date1").charFormat().fontPointSize(), 9.);
    QCOMPARE(doc.find("Body1").charFormat().fontPointSize(), 16.);
    QCOMPARE(doc.find("Body2").charFormat().fontPointSize(), 9.);
  }

  void articleFonts()
  {
    QFont body, title;
    body.setWeight(QFont::Light);
    body.setItalic(true);
    title.setWeight(QFont::Medium);
    QTextDocument doc;
    doc.setHtml(QStringLiteral("<style>body, td { %1 } .title, .title a { %2 }"
                               ".title a.unread { font-weight:bold; }</style>"
                               "<table><tr><td class='title'><a href='x'>Title</a>"
                               "<a class='unread' href='y'>Unread</a></td></tr>"
                               "<tr><td>Article</td></tr></table>")
                .arg(FontStyle::css(body), FontStyle::css(title)));
    QCOMPARE(doc.find("Article").charFormat().fontWeight(), int(QFont::Light));
    QVERIFY(doc.find("Article").charFormat().fontItalic());
    QCOMPARE(doc.find("Title").charFormat().fontWeight(), int(QFont::Medium));
    QVERIFY(!doc.find("Title").charFormat().fontItalic());
    QCOMPARE(doc.find("Unread").charFormat().fontWeight(), int(QFont::Bold));
  }

  void smoothFavicons()
  {
    QPixmap source(16, 16);
    source.fill(Qt::white);
    QPainter pattern(&source);
    pattern.fillRect(0, 0, 7, 16, Qt::black);
    pattern.end();
    QBuffer png;
    QVERIFY(png.open(QIODevice::WriteOnly));
    QVERIFY(source.save(&png, "PNG"));

    const QIcon modelIcon = AppIcon::feedPixmap(source);
    const QIcon titleIcon = AppIcon::feed(png.data());
    const QSize small(12, 12);
    AppIcon::setFaviconSharpening(true);
    QCOMPARE(AppIcon::pixmap(modelIcon, small, 1).toImage().convertToFormat(QImage::Format_RGB32),
             source.scaled(small, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                 .toImage().convertToFormat(QImage::Format_RGB32));
    for (qreal dpr : {1.0, 1.125, 1.4, 2.0}) {
      const QSize pixels = source.size() * dpr;
      const QImage expected = source.scaled(pixels, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                                  .toImage().convertToFormat(QImage::Format_RGB32);
      for (const auto &icon : {modelIcon, titleIcon}) {
        const auto render = [&](bool sharpen) {
          AppIcon::setFaviconSharpening(sharpen);
          QImage result(pixels, QImage::Format_RGB32);
          result.setDevicePixelRatio(dpr);
          result.fill(Qt::red);
          QPainter painter(&result);
          icon.paint(&painter, source.rect());
          painter.end();
          result.setDevicePixelRatio(1);
          return result;
        };
        const QImage smooth = render(false);
        const QImage sharp = render(true);
        QCOMPARE(smooth, expected);
        if (dpr < 1.2) {
          QCOMPARE(sharp, smooth);
        } else {
          QVERIFY(sharp != smooth);
          // The edge should get steeper without creating new light or dark bands.
          const int y = sharp.height() / 2;
          for (int x = 1; x < sharp.width(); ++x)
            QVERIFY(qRed(sharp.pixel(x, y)) >= qRed(sharp.pixel(x - 1, y)));
        }
        QCOMPARE(render(false), smooth);
        QCOMPARE(render(true), sharp);
      }
    }
  }

  void faviconEdgeLimits()
  {
    QPixmap source(20, 20);
    source.fill(Qt::transparent);
    QPainter painter(&source);
    painter.fillRect(2, 2, 8, 16, QColor(48, 80, 192));
    painter.fillRect(10, 2, 8, 16, QColor(208, 80, 64));
    painter.end();
    const QIcon icon = AppIcon::feedPixmap(source);
    AppIcon::setFaviconSharpening(false);
    const QImage smooth = AppIcon::pixmap(icon, QSize(24, 24), 1).toImage();
    AppIcon::setFaviconSharpening(true);
    const QImage sharp = AppIcon::pixmap(icon, QSize(24, 24), 1).toImage();
    QVERIFY(sharp != smooth);
    for (int y = 0; y < sharp.height(); ++y) {
      for (int x = 0; x < sharp.width(); ++x) {
        const QRgb before = smooth.pixel(x, y), after = sharp.pixel(x, y);
        QCOMPARE(qAlpha(after), qAlpha(before));
        if (qAlpha(before) < 255) {
          QCOMPARE(after, before);
        } else {
          QVERIFY(qRed(after) >= 48 && qRed(after) <= 208);
          QCOMPARE(qGreen(after), 80);
          QVERIFY(qBlue(after) >= 64 && qBlue(after) <= 192);
        }
      }
    }
  }

  void inheritedBrushes()
  {
    QTreeView view;
    view.setObjectName("newsView_");
    QPalette palette = qApp->palette();
    palette.setColor(QPalette::Active, QPalette::AlternateBase, QColor(0, 0, 0, 9));
    palette.setColor(QPalette::Inactive, QPalette::AlternateBase, QColor(255, 255, 255, 15));
    qApp->setPalette(palette);
    view.ensurePolished();
    ListAppearance colors;
    colors.background = "#112233";
    colors.apply(&view);
    for (auto group : {QPalette::Active, QPalette::Inactive})
      QCOMPARE(view.palette().brush(group, QPalette::AlternateBase),
               palette.brush(group, QPalette::AlternateBase));
    colors.alternate = "#0f224466";
    colors.apply(&view);
    QCOMPARE(view.palette().color(QPalette::AlternateBase), QColor(0x22, 0x44, 0x66, 15));
    colors.alternate = "#224466";
    colors.apply(&view);
    QCOMPARE(view.palette().color(QPalette::AlternateBase), QColor("#224466"));
    ListAppearance().apply(&view);
    QVERIFY(view.styleSheet().isEmpty());
    for (auto group : {QPalette::Active, QPalette::Inactive})
      QCOMPARE(view.palette().brush(group, QPalette::AlternateBase),
               palette.brush(group, QPalette::AlternateBase));
  }

  void selectedSemanticColors()
  {
    struct Probe : DelegateWithoutFocus {
      using DelegateWithoutFocus::DelegateWithoutFocus;
      using DelegateWithoutFocus::initStyleOption;
    } delegate(nullptr);
    QStandardItemModel model(1, 1);
    const QModelIndex index = model.index(0, 0);
    model.setData(index, QColor("#aa3300"), Qt::ForegroundRole);
    model.setData(index, QColor("#ffcc55"), Qt::BackgroundRole);
    QStyleOptionViewItem option;
    option.state = QStyle::State_HasFocus;
    delegate.initStyleOption(&option, index);
    QCOMPARE(option.palette.text().color(), QColor("#aa3300"));
    QCOMPARE(option.backgroundBrush.color(), QColor("#ffcc55"));
    option.palette = qApp->palette();
    option.state = QStyle::State_Selected;
    delegate.initStyleOption(&option, index);
    QCOMPARE(option.palette, qApp->palette());
    QCOMPARE(option.backgroundBrush.style(), Qt::NoBrush);
  }

  void hover()
  {
    QStandardItemModel model(4, 2);
    QTreeView view;
    view.setObjectName("newsView_");
    view.setModel(&model);
    view.setHeaderHidden(true);
    view.setAlternatingRowColors(true);
    view.setSelectionBehavior(QTreeView::SelectRows);
    view.setItemDelegate(new DelegateWithoutFocus(&view));
    const QColor label("#fa9933");
    model.setData(model.index(2, 0), label, Qt::BackgroundRole);
    ListAppearance colors;
    colors.background = "#ffffff";
    colors.alternate = "#eeeeee";
    colors.selectedBackground = "#123456";
    colors.hover = ListAppearance::Cells;
    colors.apply(&view);
    view.show();
    view.setCurrentIndex(model.index(3, 0));
    QVERIFY(view.viewport()->testAttribute(Qt::WA_Hover));

    const auto hover = [&](int row, int column = 0) {
      const QPoint point = view.visualRect(model.index(row, column)).center();
      QTest::mouseMove(view.viewport(), point);
      const auto image = view.viewport()->grab().toImage();
      return image.pixelColor(point * image.devicePixelRatio());
    };
    const QColor regular = hover(0);
    QVERIFY(regular.red() < 255);
    QCOMPARE(hover(0, 1), regular);
    const QColor alternate = hover(1);
    QVERIFY(alternate.red() < 238);
    QVERIFY(alternate != regular);
    const QColor tintedLabel = hover(2);
    QVERIFY(tintedLabel != label && tintedLabel.red() > tintedLabel.green());
    QCOMPARE(hover(3), QColor("#123456"));

    // Dark and OLED put the darker stripe on opposite rows. Compare
    // against both resting backgrounds, not just the one under the mouse.
    for (bool oled : {false, true}) {
      colors.background = oled ? "#000000" : "#464546";
      colors.alternate = oled ? "#181818" : "#3a393a";
      colors.selectedBackground = oled ? "#242424" : "#262527";
      colors.apply(&view);
      const int brighter = qMax(qGray(QColor(colors.background).rgb()),
                                qGray(QColor(colors.alternate).rgb()));
      for (int row : {0, 1}) {
        const QColor tinted = hover(row);
        QVERIFY(qGray(tinted.rgb()) >= brighter + 15);
        QVERIFY(tinted.blue() - tinted.red() >= 20);
      }
      QCOMPARE(hover(3), QColor(colors.selectedBackground));
      view.setAlternatingRowColors(false);
      QVERIFY(qGray(hover(0).rgb()) >= qGray(QColor(colors.background).rgb()) + 15);
      view.setAlternatingRowColors(true);
    }
    colors.hover = ListAppearance::Native;
    colors.apply(&view);
    QCOMPARE(hover(2), label);
    QCOMPARE(hover(0), QColor(Qt::black));
  }

  void treeHover()
  {
    QStandardItemModel model(2, 2);
    auto *folder = new QStandardItem;
    model.setItem(0, 0, folder);
    folder->appendRow({new QStandardItem, new QStandardItem});
    QTreeView view;
    view.setObjectName("feedsView_");
    view.setModel(&model);
    view.setItemDelegate(new FeedTreeDelegate(&view));
    view.setHeaderHidden(true);
    view.setSelectionBehavior(QTreeView::SelectRows);
    view.expandAll();
    ListAppearance colors;
    colors.background = "#464546";
    colors.selectedBackground = "#123456";
    colors.hover = ListAppearance::Tree;
    colors.apply(&view);
    view.show();
    view.setCurrentIndex(model.index(1, 0));
    const QPoint point = view.visualRect(folder->child(0)->index()).center();
    QTest::mouseMove(view.viewport(), point);
    auto image = view.viewport()->grab().toImage();
    const auto pixel = [&](int x) {
      return image.pixelColor(QPoint(x, point.y()) * image.devicePixelRatio());
    };
    QVERIFY(pixel(point.x()) != QColor(colors.background));
    QCOMPARE(pixel(5), pixel(point.x()));
    QCOMPARE(pixel(view.indentation() + 5), pixel(point.x()));
    QCOMPARE(pixel(150), pixel(point.x()));

    // Hovering a folder must leave the expansion indicator visible.
    const QPoint parent = view.visualRect(folder->index()).center();
    QTest::mouseMove(view.viewport(), parent);
    image = view.viewport()->grab().toImage();
    const auto branch = [&](int x) {
      return image.pixelColor(QPoint(x, parent.y()) * image.devicePixelRatio());
    };
    QCOMPARE(branch(1), branch(parent.x()));
    bool arrow = false;
    for (int x = 2; x < view.indentation(); ++x)
      arrow |= branch(x) != branch(1);
    QVERIFY(arrow);

    view.setCurrentIndex(folder->index());
    image = view.viewport()->grab().toImage();
    QCOMPARE(branch(1), QColor(colors.selectedBackground));
    QCOMPARE(branch(parent.x()), QColor(colors.selectedBackground));

    QTest::mouseMove(view.viewport(), point);
    for (auto mode : {ListAppearance::Native, ListAppearance::Tree}) {
      colors.hover = mode;
      colors.apply(&view);
      image = view.viewport()->grab().toImage();
      QCOMPARE(pixel(5), pixel(point.x()));
      QCOMPARE(pixel(5) == QColor(colors.background), mode == ListAppearance::Native);
    }
  }

  void selection()
  {
    QStandardItemModel model(4, 2);
    QTreeView view;
    view.setObjectName("feedsView_");
    view.setLayoutDirection(Qt::LeftToRight);
    view.setModel(&model);
    view.setItemDelegate(new FeedTreeDelegate(&view));
    view.setSelectionMode(QAbstractItemView::ExtendedSelection);
    view.setSelectionBehavior(QAbstractItemView::SelectRows);
    view.setAlternatingRowColors(true);
    view.setHeaderHidden(true);
    view.resize(300, 200);
    ListAppearance colors;
    colors.background = "#eeeeee";
    colors.alternate = "#cccccc";
    colors.selectedText = "#ffffff";
    colors.selectedBackground = "#123456";
    colors.apply(&view);
    view.show();
    auto *selection = view.selectionModel();
    for (int row : {0, 2}) {
      model.setData(model.index(row, 0), QColor("#884422"), Qt::BackgroundRole);
      selection->select(model.index(row, 0), QItemSelectionModel::Select | QItemSelectionModel::Rows);
    }
    selection->setCurrentIndex(model.index(1, 0), QItemSelectionModel::NoUpdate);
    QTest::mouseMove(view.viewport(), view.visualRect(model.index(0, 0)).center());
    const auto sample = [&](int row, int x) {
      const int y = view.visualRect(model.index(row, 0)).center().y();
      const auto image = view.viewport()->grab().toImage();
      return image.pixelColor(QPoint(x, y) * image.devicePixelRatio());
    };
    for (int row : {0, 2}) {
      for (int x : {5, 60, 160}) // indentation and both cells
        QCOMPARE(sample(row, x), QColor("#123456"));
    }
    QCOMPARE(sample(1, 60), QColor("#cccccc"));
    colors.selectedBackground.clear();
    colors.selectedText.clear();
    colors.forceSelection = true;
    colors.apply(&view);
    QCOMPARE(sample(0, 60), qApp->palette().highlight().color());
    QPalette next = qApp->palette();
    next.setColor(QPalette::Highlight, QColor("#336699"));
    qApp->setPalette(next);
    colors.apply(&view);
    QCOMPARE(sample(0, 60), next.highlight().color());
    next.setColor(QPalette::Inactive, QPalette::Highlight, QColor("#557799"));
    qApp->setPalette(next);
    colors.apply(&view);
    for (bool active : {true, false}) {
      QStyleOptionViewItem option;
      option.initFrom(&view);
      option.widget = &view;
      option.rect = QRect(0, 0, 100, 24);
      option.state |= QStyle::State_Selected | QStyle::State_MouseOver;
      option.state.setFlag(QStyle::State_Active, active);
      QImage image(option.rect.size(), QImage::Format_RGB32);
      image.fill(Qt::black);
      QPainter painter(&image);
      view.itemDelegate()->paint(&painter, option, model.index(0, 0));
      painter.end();
      QCOMPARE(image.pixelColor(50, 12), next.color(active ? QPalette::Active : QPalette::Inactive,
                                                   QPalette::Highlight));
    }
    selection->clearSelection();
    QCOMPARE(sample(2, 60), QColor("#884422"));
    view.setAlternatingRowColors(false);
    QCOMPARE(sample(1, 60), QColor("#eeeeee"));
  }
};

QTEST_MAIN(ListAppearanceTest)
#include "test_listappearance.moc"
