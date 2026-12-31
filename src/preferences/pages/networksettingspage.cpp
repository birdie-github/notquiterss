// SPDX-License-Identifier: GPL-3.0-or-later
#include "networksettingspage.h"

#include "app/globals.h"
#include "network/websiteoverrides.h"
#include "preferences/optionsdialog.h"
#include "preferences/optionspagebuilder.h"
#include "preferences/settings.h"
#include "widgets/lineedit.h"

#include <QCheckBox>
#include <QComboBox>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>

NetworkSettingsPage::NetworkSettingsPage(QWidget *parent,
                                         QVector<OptionSearchEntry> *searchEntries,
                                         int pageIndex)
  : QFrame(parent)
{
  setFrameStyle(QFrame::StyledPanel | QFrame::Plain);
  auto *layout = new QVBoxLayout(this);
  OptionsPageBuilder b(this, layout, pageIndex, -1, searchEntries);

  b.radio(directConnectionButton_, OptionsDialog::tr("Direct connection to the Internet"),
          QStringLiteral("proxy network"));
  b.radio(systemProxyButton_, OptionsDialog::tr("System proxy configuration (if available)"),
          QStringLiteral("proxy network"));
  b.radio(manualProxyButton_, OptionsDialog::tr("Manual proxy configuration:"),
          QStringLiteral("HTTP SOCKS5 host port username password"));

  QWidget *manualWidget = b.indented(QMargins(0, 0, 0, 0), [this](OptionsPageBuilder &sub) {
    sub.row([this](OptionsRowBuilder &r) {
      r.combo(typeProxy_, {QStringLiteral("HTTP"), QStringLiteral("SOCKS5")});
      r.label(OptionsDialog::tr("Proxy server:"));
      r.lineEdit(editHost_);
      r.label(OptionsDialog::tr("Port:"));
      r.lineEdit(editPort_);
      editPort_->setFixedWidth(60);
    }, QMargins(0, 0, 0, 0), false);
    sub.row([this](OptionsRowBuilder &r) {
      r.label(OptionsDialog::tr("Username:"));
      r.lineEdit(editUser_);
      r.label(OptionsDialog::tr("Password:"));
      r.lineEdit(editPassword_);
      editPassword_->setEchoMode(QLineEdit::Password);
    }, QMargins(0, 0, 0, 0), false);
    sub.stretch();
  });
  OptionsPageBuilder::bindEnabled(manualProxyButton_, {manualWidget});
  b.spacing(20);

  b.label(OptionsDialog::tr("Network options for feed updates (requires application restart):"));
  b.grid(QMargins(15, 0, 5, 0), 1, [this](OptionsGridBuilder &g) {
    g.addSpinRow(0, OptionsDialog::tr("Request timeout:"), timeoutRequest_, 0, 300,
                 OptionsDialog::tr("seconds"), QString(),
                 QStringLiteral("connection wait seconds"));
    g.addSpinRow(1, OptionsDialog::tr("Number of requests:"), numberRequests_, 1, 10, QString(), QString(),
                 QStringLiteral("parallel concurrent connections threads"));
    g.addSpinRow(2, OptionsDialog::tr("Number of retries:"), numberRepeats_, 1, 10, QString(), QString(),
                 QStringLiteral("retry attempts"));
  });
  b.spacing(20);

  const QString tlsTip = OptionsDialog::tr(
      "The default (1.2) allows TLS 1.3 when available. Choose 1.3 to reject HTTPS "
      "connections to servers that only support older versions. This can prevent feeds, "
      "images and downloads from loading. Plain HTTP is unaffected. Restart to apply.");
  b.comboRow(minimumTls_, OptionsDialog::tr("Minimum TLS version (requires restart):"),
             {QStringLiteral("1.2"), QStringLiteral("1.3")},
             QStringLiteral("https ssl security protocol 1.2 1.3"), tlsTip);
  minimumTls_->setCurrentIndex(AppSettings::requireTls13.get() ? 1 : 0);
  connect(minimumTls_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int index) {
    // Options pages are recreated each time the dialog opens.
    static bool confirmedThisSession = false;
    if (index != 1 || confirmedThisSession) return;

    QMessageBox warning(QMessageBox::Warning, OptionsDialog::tr("Require TLS 1.3?"),
                        OptionsDialog::tr("Some websites still support only TLS 1.2. Requiring TLS 1.3 "
                                          "will prevent feeds, images and downloads from those sites "
                                          "from loading.\n\nThe default minimum of TLS 1.2 already allows "
                                          "TLS 1.3 and newer versions when available."),
                        QMessageBox::NoButton, this);
    auto *confirm = warning.addButton(OptionsDialog::tr("Confirm"), QMessageBox::AcceptRole);
    warning.addButton(QMessageBox::Cancel);
    warning.setDefaultButton(QMessageBox::Cancel);
    warning.exec();
    if (warning.clickedButton() == confirm) {
      confirmedThisSession = true;
    } else {
      QSignalBlocker blocker(minimumTls_);
      minimumTls_->setCurrentIndex(0);
    }
  });
  b.spacing(20);

  b.check(customUserAgent_, OptionsDialog::tr("Use custom User-Agent"), QString(),
          QStringLiteral("ua header browser fingerprint"));
  b.indented(QMargins(15, 0, 5, 0), [this](OptionsPageBuilder &sub) {
    userAgentEdit_ = new LineEdit();
    Settings userAgentSettings(QStringLiteral("Settings"));
    hadStoredCustomUserAgent_ = userAgentSettings.contains(QStringLiteral("userAgent"));
    const bool useCustomUserAgent = userAgentSettings.contains(QStringLiteral("useCustomUserAgent"))
        ? userAgentSettings.value(QStringLiteral("useCustomUserAgent"), false).toBool()
        : hadStoredCustomUserAgent_;
    userAgentEdit_->setText(hadStoredCustomUserAgent_
        ? userAgentSettings.value(QStringLiteral("userAgent")).toString()
        : QString());
    userAgentEdit_->setPlaceholderText(OptionsDialog::tr("Enter a custom User-Agent"));
    userAgentEdit_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    userAgentEdit_->setMinimumWidth(0);
    customUserAgent_->setChecked(useCustomUserAgent);
    userAgentEdit_->setEnabled(useCustomUserAgent);
    sub.addWidget(userAgentEdit_);

    connect(customUserAgent_, &QCheckBox::toggled, this, [this](bool checked) {
      if (checked && !hadStoredCustomUserAgent_ && !userAgentWarningAccepted_) {
        QMessageBox warning(QMessageBox::Warning, OptionsDialog::tr("Custom User-Agent"),
                            OptionsDialog::tr("A custom User-Agent can make this application's requests more distinctive "
                                  "and may make them easier to identify or fingerprint. Only change it if "
                                  "you understand the implications."),
                            QMessageBox::NoButton, this);
        QPushButton *continueButton = warning.addButton(OptionsDialog::tr("Continue"), QMessageBox::AcceptRole);
        warning.addButton(QMessageBox::Cancel);
        warning.setDefaultButton(QMessageBox::Cancel);
        warning.exec();
        if (warning.clickedButton() != continueButton) {
          QSignalBlocker blocker(customUserAgent_);
          customUserAgent_->setChecked(false);
          userAgentEdit_->setEnabled(false);
          return;
        }
        userAgentWarningAccepted_ = true;
      }
      userAgentEdit_->setEnabled(checked);
    });
  });
  b.stretch(1);
}

void NetworkSettingsPage::setProxy(const QNetworkProxy &proxy)
{
  networkProxy_ = proxy;
  updateProxy();
}

void NetworkSettingsPage::updateProxy()
{
  switch (networkProxy_.type()) {
  case QNetworkProxy::HttpProxy:
  case QNetworkProxy::Socks5Proxy:
    manualProxyButton_->setChecked(true);
    typeProxy_->setCurrentIndex(networkProxy_.type() == QNetworkProxy::Socks5Proxy ? 1 : 0);
    break;
  case QNetworkProxy::NoProxy:
    directConnectionButton_->setChecked(true);
    break;
  case QNetworkProxy::DefaultProxy:
  default:
    systemProxyButton_->setChecked(true);
  }
  editHost_->setText(networkProxy_.hostName());
  editPort_->setText(QVariant(networkProxy_.port()).toString());
  editUser_->setText(networkProxy_.user());
  editPassword_->setText(networkProxy_.password());
}

void NetworkSettingsPage::applyProxy()
{
  if (systemProxyButton_->isChecked()) {
    networkProxy_.setType(QNetworkProxy::DefaultProxy);
  } else if (manualProxyButton_->isChecked()) {
    networkProxy_.setType(typeProxy_->currentIndex() == 1
                           ? QNetworkProxy::Socks5Proxy
                           : QNetworkProxy::HttpProxy);
  } else {
    networkProxy_.setType(QNetworkProxy::NoProxy);
  }
  networkProxy_.setHostName(editHost_->text());
  networkProxy_.setPort(editPort_->text().toUShort());
  networkProxy_.setUser(editUser_->text());
  networkProxy_.setPassword(editPassword_->text());
}

bool NetworkSettingsPage::validate()
{
  if (manualProxyButton_->isChecked() && editPort_->text().toUShort() == 0) {
    QMessageBox::warning(this, OptionsDialog::tr("Manual proxy configuration:"),
                         OptionsDialog::tr("Enter a proxy port from 1 to 65535."));
    editPort_->setFocus();
    editPort_->selectAll();
    return false;
  }
  if (customUserAgent_->isChecked() && !WebsiteOverrides::isValidUserAgent(userAgentEdit_->text())) {
    QMessageBox::warning(this, OptionsDialog::tr("Custom User-Agent"),
                         OptionsDialog::tr("Enter a nonempty User-Agent without control characters or disable the custom User-Agent option."));
    return false;
  }
  return true;
}

void NetworkSettingsPage::save()
{
  Settings userAgentSettings(QStringLiteral("Settings"));
  const bool requireTls13 = minimumTls_->currentIndex() == 1;
  if (requireTls13 != AppSettings::requireTls13.get())
    AppSettings::requireTls13.set(requireTls13);
  const bool useCustomUserAgent = customUserAgent_->isChecked();
  const QString customUserAgent = userAgentEdit_->text().trimmed();
  userAgentSettings.setValue(QStringLiteral("useCustomUserAgent"), useCustomUserAgent);
  if (useCustomUserAgent || hadStoredCustomUserAgent_ || userAgentWarningAccepted_) {
    userAgentSettings.setValue(QStringLiteral("userAgent"), customUserAgent);
  }
  globals.setUserAgent(useCustomUserAgent, customUserAgent);

  applyProxy();
}
