// SPDX-License-Identifier: GPL-3.0-or-later
#include "filemanager.h"
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <shlobj.h>
#elif defined(Q_OS_MAC)
#include <QProcess>
#endif
#include <QUrl>
#include <QDebug>
#ifdef HAVE_FILEMANAGER_DBUS
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#endif

void FileManager::openDirectory(const QString &directory)
{
  if (directory.isEmpty()) return;
  if (!QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(directory).absoluteFilePath())))
    qWarning() << "Could not open directory:" << directory;
}

void FileManager::showFile(const QString &path)
{
  if (path.isEmpty()) return;
  const QFileInfo info(path);
  const QString fileName = info.absoluteFilePath();
  const QString directory = info.absolutePath();
  if (info.exists()) {
#ifdef Q_OS_WIN
    const QString nativePath = QDir::toNativeSeparators(fileName);
    HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (SUCCEEDED(result)) {
      PIDLIST_ABSOLUTE item = nullptr;
      result = SHParseDisplayName(reinterpret_cast<LPCWSTR>(nativePath.utf16()),
                                  nullptr, &item, 0, nullptr);
      if (SUCCEEDED(result)) {
        // A zero child count selects the absolute item in its parent folder.
        result = SHOpenFolderAndSelectItems(item, 0, nullptr, 0);
        CoTaskMemFree(item);
      }
      CoUninitialize();
    }
    if (SUCCEEDED(result)) return;
    qWarning() << "Could not select file in Explorer:" << fileName << "HRESULT:" << result;
#elif defined(Q_OS_MAC)
    if (QProcess::startDetached("/usr/bin/open", {"-R", fileName})) return;
    qWarning() << "Could not start open to show file:" << fileName;
#elif defined(HAVE_FILEMANAGER_DBUS)
    QDBusMessage message = QDBusMessage::createMethodCall("org.freedesktop.FileManager1",
        "/org/freedesktop/FileManager1", "org.freedesktop.FileManager1", "ShowItems");
    message << QStringList{QUrl::fromLocalFile(fileName).toString(QUrl::FullyEncoded)} << QString();
    auto *watcher = new QDBusPendingCallWatcher(
        QDBusConnection::sessionBus().asyncCall(message, 1500), QCoreApplication::instance());
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, watcher,
                      [directory, fileName](QDBusPendingCallWatcher *finished) {
      const QDBusPendingReply<> reply = *finished;
      if (reply.isError()) {
        qWarning() << "FileManager1.ShowItems failed:" << reply.error().message()
                      << ", falling back to directory open for:" << fileName;
        FileManager::openDirectory(directory);
      }
      finished->deleteLater();
    });
    return;
#endif
  }
  FileManager::openDirectory(directory);
}
