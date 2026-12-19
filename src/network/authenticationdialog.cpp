/* ============================================================
* QuiteRSS is an open-source cross-platform RSS/Atom news feeds reader
* © 2011-2020 QuiteRSS Project
* © 2026 Artem S. Tashkinov <aros@gmx.com> and ChatGPT
*
* This program is free software: you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation, either version 3 of the License, or
* (at your option) any later version.
*
* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU General Public License for more details.
*
* You should have received a copy of the GNU General Public License
* along with this program.  If not, see <https://www.gnu.org/licenses/>.
* ============================================================ */
#include "authenticationdialog.h"
#include "credentialscope.h"
#include "database/credentialstore.h"

AuthenticationDialog::AuthenticationDialog(const QUrl &url,
                                           QAuthenticator *auth,
                                           QWidget *parent)
  : AuthenticationDialog(CredentialScope::origin(url).toString(),
                         CredentialScope::server(url, auth->realm()), auth, parent)
{
}

AuthenticationDialog::AuthenticationDialog(const QNetworkProxy &proxy,
                                           QAuthenticator *auth,
                                           QWidget *parent)
  : AuthenticationDialog(proxy.hostName() + QLatin1Char(':') + QString::number(proxy.port()),
                         CredentialScope::proxy(proxy, auth->realm()), auth, parent)
{
}

AuthenticationDialog::AuthenticationDialog(const QString &server, const QString &scope,
                                           QAuthenticator *auth, QWidget *parent)
  : Dialog(parent, Qt::MSWindowsFixedSizeDialogHint),
    auth_(auth), server_(server), scope_(scope)
{
  save_ = new QCheckBox(tr("Save password"), this);
  save_->setChecked(false);

  CredentialStore::Credentials creds;
  // Qt returns the attempted credentials on a repeated HTTP or proxy
  // challenge. Let the user correct them instead of replaying the store.
  if (auth->user().isEmpty() && auth->password().isEmpty() &&
      CredentialStore::load(scope_, creds) &&
      (!creds.username.isEmpty() || !creds.password.isEmpty())) {
    auth_->setUser(creds.username);
    auth_->setPassword(creds.password);
    save_->setChecked(true);
  } else {
    setWindowTitle(tr("Authorization required"));
    setMinimumWidth(400);

    user_ = new LineEdit(this);
    user_->setText(auth->user());
    pass_ = new LineEdit(this);
    pass_->setEchoMode(QLineEdit::Password);

    const auto plainLabel = [](const QString &text) {
      auto *label = new QLabel();
      label->setTextFormat(Qt::PlainText);
      label->setText(text);
      return label;
    };

    QGridLayout *layout = new QGridLayout();
    layout->addWidget(new QLabel(tr("Server:")), 0, 0);
    layout->addWidget(plainLabel(server_), 0, 1);
    layout->addWidget(new QLabel(tr("Message:")), 1, 0);
    layout->addWidget(plainLabel(auth->realm()), 1, 1);
    layout->addWidget(new QLabel(tr("Username:")), 2, 0);
    layout->addWidget(user_, 2, 1);
    layout->addWidget(new QLabel(tr("Password:")), 3, 0);
    layout->addWidget(pass_, 3, 1);

    pageLayout->addLayout(layout);
    pageLayout->addSpacing(10);
    pageLayout->addWidget(save_);

    buttonBox->addButton(QDialogButtonBox::Ok);
    buttonBox->addButton(QDialogButtonBox::Cancel);
    connect(buttonBox, &QDialogButtonBox::accepted, this, &AuthenticationDialog::acceptDialog);
  }
}

void AuthenticationDialog::acceptDialog()
{
  auth_->setUser(user_->text());
  auth_->setPassword(pass_->text());

  if (save_->isChecked()) {
    CredentialStore::save(scope_, user_->text(), pass_->text(), true);
  }

  accept();
}
