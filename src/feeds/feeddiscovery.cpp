// SPDX-License-Identifier: GPL-3.0-or-later
#include "common/tooltip.h"
#include "feeddiscovery.h"
#include "network/feedurl.h"
#include "feeds/update/feedxml.h"
#include "feeds/update/requestfeed.h"
#include "network/credentialscope.h"
#include "network/networkpolicy.h"
#include <utility>

#include <QtWidgets>
#include <libxml/HTMLparser.h>

namespace {
constexpr int probePauseSeconds = 2;
constexpr int maxDirectoryLinks = 8;

QString takeText(xmlChar *value)
{
  QString result = QString::fromUtf8(reinterpret_cast<const char *>(value));
  xmlFree(value);
  return result;
}

QString attr(xmlNode *node, const char *name)
{
  return takeText(xmlGetProp(node, BAD_CAST name));
}

bool named(xmlNode *node, const char *name)
{
  return node->type == XML_ELEMENT_NODE && xmlStrEqual(node->name, BAD_CAST name);
}

bool feedHint(const QString &value)
{
  static const QRegularExpression hint("(^|[^a-z])(rss|atom)($|[^a-z])",
                                       QRegularExpression::CaseInsensitiveOption);
  return hint.match(value).hasMatch();
}

// libxml2 bounds the nesting depth. Each node is visited once, including
// descendants of anchors (e.g. an RSS icon whose alt supplies the label).
struct Links {
  QString base;
  QStringList hrefs;
  QSet<QString> advertised;
  QHash<QString, QString> names;
  bool truncated = false;
  bool advertisedOnly = false;

  void read(const QByteArray &html, const QString &charset, int limit)
  {
    truncated = html.size() > limit;
    const QByteArray encoding = charset.trimmed().toLatin1();
    htmlDocPtr doc = htmlReadMemory(html.constData(), int(qMin<qint64>(html.size(), limit)),
        nullptr, encoding.isEmpty() ? nullptr : encoding.constData(),
        HTML_PARSE_NONET | HTML_PARSE_NOERROR | HTML_PARSE_NOWARNING | HTML_PARSE_RECOVER);
    if (doc) {
      walk(xmlDocGetRootElement(doc));
      xmlFreeDoc(doc);
    } else truncated = true;
  }

  void walk(xmlNode *node, bool *anchorHint = nullptr, QString *altLabel = nullptr)
  {
    for (; node; node = node->next) {
      if (named(node, "script") || named(node, "style") || named(node, "template")) continue;
      if (altLabel && altLabel->isEmpty() && named(node, "img"))
        *altLabel = attr(node, "alt").simplified();
      if (anchorHint && !*anchorHint) {
        if (node->type == XML_TEXT_NODE)
          *anchorHint = feedHint(QString::fromUtf8(reinterpret_cast<const char *>(node->content)));
        else if (named(node, "img")) *anchorHint = feedHint(attr(node, "alt"));
      }
      if (node->type != XML_ELEMENT_NODE) continue;
      if (base.isEmpty() && named(node, "base")) base = attr(node, "href");
      const bool anchor = !advertisedOnly && named(node, "a");
      bool match = false;
      if (anchor) {
        match = feedHint(attr(node, "href")) || feedHint(attr(node, "title")) ||
                feedHint(attr(node, "aria-label")) || feedHint(attr(node, "alt"));
      } else if (named(node, "link")) {
        const QString type = attr(node, "type").section(';', 0, 0).trimmed().toLower();
        match = (type == "application/rss+xml" || type == "application/atom+xml") &&
            attr(node, "rel").simplified().toLower().split(' ').contains("alternate");
      }
      QString imageAlt;
      walk(node->children, anchor ? &match : anchorHint, anchor ? &imageAlt : altLabel);
      if (match) {
        const QString href = attr(node, "href").trimmed();
        if (href.isEmpty()) continue;
        if (!hrefs.contains(href)) {
          if (hrefs.size() >= 32) { truncated = true; continue; }
          hrefs.append(href);
        }
        if (!anchor) advertised.insert(href);
        QString label = attr(node, "title").simplified();
        if (anchor && label.isEmpty()) label = attr(node, "aria-label").simplified();
        if (anchor && label.isEmpty()) label = takeText(xmlNodeGetContent(node)).simplified();
        if (anchor && label.isEmpty()) label = attr(node, "alt").simplified();
        if (label.isEmpty()) label = imageAlt;
        if (!label.isEmpty() && (!anchor || !names.contains(href)))
          names.insert(href, label.left(256));
      }
    }
  }
};
}

class FeedDiscovery::ProbeUrlLabel final : public QLabel
{
public:
  explicit ProbeUrlLabel(QWidget *parent) : QLabel(parent)
  {
    setTextFormat(Qt::PlainText);
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
  }

  void setUrl(const QString &url)
  {
    url_ = url;
    setToolTip(QStringLiteral("<qt>") + url.toHtmlEscaped() + QStringLiteral("</qt>"));
    setAccessibleName(url);
    updateText();
  }

protected:
  void resizeEvent(QResizeEvent *event) override
  {
    QLabel::resizeEvent(event);
    updateText();
  }

  void changeEvent(QEvent *event) override
  {
    QLabel::changeEvent(event);
    if (event->type() == QEvent::FontChange) updateText();
  }

private:
  void updateText()
  {
    setText(fontMetrics().elidedText(url_, Qt::ElideMiddle, contentsRect().width()));
  }

  QString url_;
};

FeedDiscovery::FeedDiscovery(const QByteArray &html, const QString &charset, const QUrl &page, const QUrl &enteredUrl,
                             int scanId, const QSet<QString> &subscriptions, bool blockedPage, QWidget *parent)
  : QDialog(parent), subscriptions_(subscriptions), scanId_(scanId)
{
  setWindowTitle(tr("Discover Feeds"));
  resize(680, 340);
  auto *layout = new QVBoxLayout(this);
  status_ = new QLabel(tr("Looking for feeds…"));
  status_->setWordWrap(true);
  layout->addWidget(status_);
  probeUrl_ = new ProbeUrlLabel(this);
  layout->addWidget(probeUrl_);
  probeUrl_->hide();
  list_ = new QTreeWidget;
  list_->setRootIsDecorated(false);
  list_->setHeaderLabels({tr("Feed"), tr("URL")});
  layout->addWidget(list_);
  buttons_ = new QDialogButtonBox(QDialogButtonBox::Cancel | QDialogButtonBox::Ok);
  auto *nextButton = buttons_->button(QDialogButtonBox::Ok);
  nextButton->setText(tr("Next"));
  nextButton->setEnabled(false);
  connect(list_, &QTreeWidget::itemChanged, this, [this, nextButton] {
    nextButton->setEnabled(!selection().isEmpty());
  });
  connect(buttons_, &QDialogButtonBox::accepted, this, &QDialog::accept);
  connect(buttons_, &QDialogButtonBox::rejected, this, &QDialog::reject);
  layout->addWidget(buttons_);

  verification_ = blockedPage;
  incomplete_ = blockedPage;
  Links links;
  if (!blockedPage) links.read(html, charset, 2 * 1024 * 1024);
  incomplete_ |= links.truncated;
  tried_.insert(page);
  QUrl base = page.resolved(QUrl(links.base));
  if (!NetworkPolicy::isHttpUrl(base)) base = page;
  auto enqueue = [&](QUrl url, bool advertised = false, const QString &name = QString()) {
    url.setFragment(QString());
    if (!NetworkPolicy::isHttpUrl(url) || !url.userInfo().isEmpty()) return;
    // Only the page's own HTTP origin has already received consent.
    if (url.scheme() == "http" && CredentialScope::origin(url) != CredentialScope::origin(page))
      url = FeedUrl::upgrade(url);
    if (url == page) return;
    if (!name.isEmpty() && (advertised || !names_.contains(url))) names_.insert(url, name);
    if (advertised) advertised_.insert(url);
    if (!pending_.contains(url)) pending_.append(url);
  };
  for (const QString &href : std::as_const(links.hrefs))
    enqueue(base.resolved(QUrl(href)), links.advertised.contains(href), links.names.value(href));

  static const QStringList fallbackPaths = {
      // Standard Root Slugs & Extensions
      "/rss", "/feed", "/feeds", "/atom", "/feed/", "/feeds/", "/rss/", "/atom/",
      "/feed.xml", "/feeds.xml", "/rss.xml", "/atom.xml", "/index.xml",
      "/index.rss", "/index.atom",
      "/rdf", "/feed.rdf", "/index.rdf", "/rss.rdf", "/rss.rss",

      // Sub-directory & Content Paths
      "/blog/feed", "/blog/rss.xml", "/blog/atom.xml",
      "/news/feed", "/news/rss.xml", "/posts/feed.xml", "/posts/index.xml",

      // Legacy Query Parameters & Platform Endpoints
      "/?feed=rss2", "/?feed=atom", "/?feed=rss", "/?feed=rdf",
      "/index.php?format=feed&type=rss", "/index.php?format=feed&type=atom",
      "/rss.php", "/backend.php", "/atom.aspx", "/rss.ashx",

      // Taxonomy / Comments Fallbacks
      "/category/feed", "/tag/feed"
  };

  // A protected homepage can still have public feeds or an RSS directory.
  static const QStringList limitedPaths = {
      "/rss", "/feed", "/feeds", "/atom", "/rss.xml", "/feed.xml", "/atom.xml"
  };
  for (const QString &path : (blockedPage ? limitedPaths : fallbackPaths)) {
    const QUrl url = page.resolved(QUrl(path));
    if (pending_.contains(url)) continue;
    enqueue(url);
    guesses_.insert(url);
  }

  // Automatic probes contact only the page origin. Ask before contacting
  // additional origins advertised in untrusted HTML.
  // The user entered one origin and the initial request already visited the final page.
  const QSet<QUrl> trusted = {CredentialScope::origin(enteredUrl), CredentialScope::origin(page)};
  QStringList hosts;
  for (const QUrl &url : std::as_const(pending_)) {
    const QUrl other = CredentialScope::origin(url);
    if (trusted.contains(other)) continue;
    QUrl display = other;
    if (display.port() == (display.scheme() == "https" ? 443 : 80)) display.setPort(-1);
    if (!hosts.contains(display.toString())) hosts.append(display.toString());
  }
  QTimer::singleShot(0, this, [this, trusted, hosts] {
    if (!hosts.isEmpty() && QMessageBox::question(this, tr("Discover Feeds"),
        tr("Also check feed links on these sites?\n\n%1").arg(hosts.join('\n')),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
      for (auto it = pending_.begin(); it != pending_.end();) {
        if (!trusted.contains(CredentialScope::origin(*it))) {
          advertised_.remove(*it);
          it = pending_.erase(it);
        }
        else ++it;
      }
    }
    if (!isVisible()) return;
    total_ = pending_.size();
    QTimer::singleShot(qMax(60000, total_ * 10000), this, [this] {
      if (!finished_) { emit stopRequests(); incomplete_ = true; finishScan(); }
    });
    next();
  });
}

QStringList FeedDiscovery::selection() const
{
  QStringList urls;
  for (int i = 0; i < list_->topLevelItemCount(); ++i) {
    auto *item = list_->topLevelItem(i);
    if (!item->isDisabled() && item->checkState(0) == Qt::Checked) urls.append(item->text(1));
  }
  return urls;
}

void FeedDiscovery::next()
{
  if (finished_) return;
  if (pending_.isEmpty()) { finishScan(); return; }
  const QUrl candidate = pending_.takeFirst();
  tried_.insert(candidate);
  const QString url = candidate.toString();
  status_->setText(tr("Checking feed URL %1 of %2").arg(++probed_).arg(total_));
  probeUrl_->setUrl(url);
  probeUrl_->show();
  emit requestUrl(scanId_, url, {}, {});
}

// Follow only explicit same-origin feed advertisements, one level deep.
// Never expand arbitrary anchors or let a directory grow the scan indefinitely.
void FeedDiscovery::checkDirectory(const QByteArray &data, const QString &charset, const QUrl &page)
{
  Links links;
  links.advertisedOnly = true;
  links.read(data, charset, 256 * 1024);
  const QUrl base = page.resolved(QUrl(links.base));
  int position = 0;
  for (const QString &href : std::as_const(links.hrefs)) {
    QUrl url = base.resolved(QUrl(href));
    url.setFragment(QString());
    if (!NetworkPolicy::isHttpUrl(url) || !url.userInfo().isEmpty() ||
        CredentialScope::origin(url) != CredentialScope::origin(page) ||
        url == page || tried_.contains(url) || advertised_.contains(url)) continue;
    if (directoryNames_.size() >= maxDirectoryLinks) { incomplete_ = true; break; }
    if (!pending_.removeOne(url)) ++total_;
    guesses_.remove(url);
    advertised_.insert(url);
    directoryNames_.insert(url, links.names.value(href));
    pending_.insert(position++, url);
  }
}

void FeedDiscovery::offerRedirect(const QUrl &url, const QUrl &target)
{
  // A bare domain may publish its directory on www. Only offer the same
  // HTTPS path with no extra parameters, once per scan.
  QUrl www = url;
  www.setHost("www." + url.host());
  if (url.scheme() != "https" || target != www || tried_.contains(www)) return;
  offeredRedirect_ = true;
  const auto answer = QMessageBox::question(this, tr("Discover Feeds"),
      tr("Also check feed links on these sites?\n\n%1").arg(CredentialScope::origin(www).toString()),
      QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
  if (answer == QMessageBox::Yes && !finished_ && isVisible()) {
    pending_.prepend(www);
    ++total_;
  }
}

void FeedDiscovery::received(int result, int id, QString requested, QString diagnostic, QByteArray data,
                             QDateTime, QString codecName, QUrl effective, QString mimeType, QString verificationKey)
{
  if (finished_ || id != scanId_) return;
  const QUrl url(requested);
  const bool advertised = advertised_.remove(url);
  const QString directoryName = directoryNames_.value(url);
  const bool guessed = guesses_.remove(url);
  if (result == RequestFeed::RateLimited) {
    rateLimited_ = true;
    pending_.clear();
  } else if (result == RequestFeed::BrowserVerification) {
    verification_ = true;
    // Count only distinct guesses on the original site, never advertisements.
    if (guessed && !verificationKey.isEmpty() && ++challenges_[verificationKey] >= 3) {
      for (const QUrl &guess : std::as_const(guesses_))
        if (pending_.removeOne(guess)) --total_;
    }
  } else if (result == RequestFeed::ProbeRedirect && guessed && verification_ && !offeredRedirect_) {
    offerRedirect(url, effective);
    if (finished_ || !isVisible()) return;
  }
  if (result < 0 && result != -5) incomplete_ = true;
  QDomDocument doc;
  QString error;
  int line, column;
  if (result >= 0 && FeedXml::parse(doc, FeedXml::decode(data, codecName), error, line, column) &&
      FeedXml::isFeed(doc)) {
    QDomElement container = doc.documentElement();
    if (container.tagName() != "feed") container = container.firstChildElement("channel");
    QString title = container.firstChildElement("title").text().simplified();
    // Separate feeds sometimes share the site's generic channel title.
    if (!directoryName.isEmpty()) title = directoryName;
    addResult(effective, title.isEmpty() ? names_.value(url) : title);
  } else if (result >= 0 && !advertised && directoryNames_.size() < maxDirectoryLinks &&
             (mimeType == "text/html" || mimeType == "application/xhtml+xml")) {
    checkDirectory(data, codecName, effective);
  } else if (advertised) {
    incomplete_ = true;
    if (diagnostic.isEmpty()) diagnostic = result < 0 ? tr("Request failed") : tr("Response was not a supported feed");
    addResult(url, directoryNames_.value(url, names_.value(url)), diagnostic);
  }
  if (pending_.isEmpty()) {
    finishScan();
    return;
  }
  status_->setText(tr("Checked feed URL %1 of %2 · Next check in %3 seconds")
                       .arg(probed_).arg(total_).arg(probePauseSeconds));
  QTimer::singleShot(probePauseSeconds * 1000, this, &FeedDiscovery::next);
}

void FeedDiscovery::addResult(const QUrl &url, QString title, const QString &detail)
{
  if (found_.contains(url)) return;
  found_.insert(url);
  const bool subscribed = subscriptions_.contains(url.toString());
  if (title.isEmpty()) title = url.host() + url.path();
  if (!detail.isEmpty()) title = tr("%1 (unverified)").arg(title);
  if (subscribed) title += tr(" (Already subscribed)");
  auto *item = new QTreeWidgetItem(list_, {title, url.toString()});
  item->setCheckState(0, Qt::Unchecked);
  item->setDisabled(subscribed);
  if (!detail.isEmpty()) {
    const QString tip = ToolTip::wrapAsHtml(detail);
    item->setToolTip(0, tip);
    item->setToolTip(1, tip);
  }
  if (!subscribed && !selectAllButton_) {
    selectAllButton_ = buttons_->addButton(tr("Select all"), QDialogButtonBox::ActionRole);
    connect(selectAllButton_, &QPushButton::clicked, this, [this] {
      for (int i = 0; i < list_->topLevelItemCount(); ++i) {
        auto *item = list_->topLevelItem(i);
        if (!item->isDisabled()) item->setCheckState(0, Qt::Checked);
      }
    });
  }
}

void FeedDiscovery::finishScan()
{
  finished_ = true;
  probeUrl_->hide();
  for (const QUrl &url : std::as_const(advertised_))
    addResult(url, directoryNames_.value(url, names_.value(url)), tr("Verification did not finish"));
  list_->resizeColumnToContents(0);
  list_->setColumnWidth(0, qMin(list_->columnWidth(0), list_->viewport()->width() / 2));
  if (rateLimited_)
    status_->setText(tr("The site is limiting requests. Scan stopped. Try again later."));
  else if (verification_)
    status_->setText(list_->topLevelItemCount()
        ? tr("Some pages require browser verification. You can still select feeds below.")
        : tr("This site requires browser verification. Try a direct RSS or Atom feed URL."));
  else if (incomplete_)
    status_->setText(list_->topLevelItemCount() ? tr("Scan incomplete. Unverified feeds can be retried.")
                                                : tr("Scan incomplete. No feeds were verified."));
  else
    status_->setText(list_->topLevelItemCount() ? tr("Select feeds to add.") : tr("No feeds found."));
  buttons_->button(QDialogButtonBox::Ok)->setEnabled(!selection().isEmpty());
  if (!incomplete_ && list_->topLevelItemCount() == 1 && !list_->topLevelItem(0)->isDisabled()) {
    list_->topLevelItem(0)->setCheckState(0, Qt::Checked);
  }
}
