// SPDX-License-Identifier: GPL-3.0-or-later
#include "widgets/appicon.h"
#include "preferences/fontstyle.h"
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
    for (qreal dpr : {1.0, 1.125, 1.4, 2.0}) {
      const QSize pixels = source.size() * dpr;
      const QImage expected = source.scaled(pixels, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                                  .toImage().convertToFormat(QImage::Format_RGB32);
      for (const auto &icon : {modelIcon, titleIcon}) {
        QImage result(pixels, QImage::Format_RGB32);
        result.setDevicePixelRatio(dpr);
        result.fill(Qt::red);
        QPainter painter(&result);
        icon.paint(&painter, source.rect());
        painter.end();
        result.setDevicePixelRatio(1);
        QCOMPARE(result, expected);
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
