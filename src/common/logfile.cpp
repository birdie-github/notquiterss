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
#include "logfile.h"
#include "platform/filemanager.h"

#include <QDir>
#include <cstdio>
#include <QMutex>
#include <QRegularExpression>
#ifdef Q_OS_WIN
#include <windows.h>
#include <io.h>
#endif


LogFile::LogFile()
{
}

namespace {
struct LogState {
  QMutex mutex;
  QFile file;
  bool fileEnabled = true;
  bool consoleEnabled = false;
  bool suppressDebug = true;
};

LogState &logState()
{
  // Qt can log during static destruction, after QApplication has gone away.
  static LogState *state = new LogState;
  return *state;
}

}

void LogFile::configure(const QString &fileName, bool enabled, bool suppressDebug)
{
  auto &state = logState();
  QMutexLocker lock(&state.mutex);
  state.file.close();
  state.file.setFileName(fileName);
  state.fileEnabled = enabled;
  state.suppressDebug = suppressDebug;
}

void LogFile::prepareConsole()
{
#ifdef Q_OS_WIN
  // Preserve shell redirection. GUI-subsystem executables may have no CRT streams.
  const bool needsOut = _fileno(stdout) < 0 || _get_osfhandle(_fileno(stdout)) == -1;
  const bool needsErr = _fileno(stderr) < 0 || _get_osfhandle(_fileno(stderr)) == -1;
  if (!needsOut && !needsErr) return;
  if (!AttachConsole(ATTACH_PARENT_PROCESS) && !GetConsoleWindow()) AllocConsole();
  auto reopen = [](FILE *stream) {
#ifdef _MSC_VER
    FILE *result = nullptr;
    freopen_s(&result, "CONOUT$", "w", stream);
#else
    (void)std::freopen("CONOUT$", "w", stream);
#endif
  };
  if (needsOut) reopen(stdout);
  if (needsErr) reopen(stderr);
#endif
}

void LogFile::enableConsole()
{
  prepareConsole();
  auto &state = logState();
  QMutexLocker lock(&state.mutex);
  state.consoleEnabled = true;
}

bool LogFile::fileLoggingEnabled()
{
  auto &state = logState();
  QMutexLocker lock(&state.mutex);
  return state.fileEnabled;
}

bool LogFile::consoleLoggingEnabled()
{
  auto &state = logState();
  QMutexLocker lock(&state.mutex);
  return state.consoleEnabled;
}

void LogFile::setFileLoggingEnabled(bool enabled)
{
  auto &state = logState();
  QMutexLocker lock(&state.mutex);
  state.fileEnabled = enabled;
  if (!enabled) state.file.close();
}

QString LogFile::urlForLog(const QUrl &url)
{
  if (!url.isValid()) return QStringLiteral("[invalid URL]");
  return url.adjusted(QUrl::RemoveUserInfo | QUrl::RemoveQuery | QUrl::RemoveFragment)
      .toString(QUrl::FullyEncoded);
}

QString LogFile::redactUrls(const QString &message)
{
  // Qt errors and process-argument diagnostics can contain embedded URLs.
  // Structured URL fields should use urlForLog() before QDebug formats them.
  static const QRegularExpression urls(QStringLiteral("\\b(?:https?|mailto):[^\\s\"<>]+"),
                                      QRegularExpression::CaseInsensitiveOption);
  QString result;
  int offset = 0;
  auto matches = urls.globalMatch(message);
  while (matches.hasNext()) {
    const auto match = matches.next();
    result += message.mid(offset, match.capturedStart() - offset);
    result += urlForLog(QUrl(match.captured()));
    offset = int(match.capturedEnd());
  }
  result += message.mid(offset);
  return result;
}

void LogFile::msgHandler(QtMsgType type, const QMessageLogContext &, const QString &msg)
{
  auto &state = logState();
  QMutexLocker lock(&state.mutex);
  const bool writeToConsole = state.consoleEnabled || type == QtFatalMsg;
  if (!writeToConsole && (msg.startsWith("libpng warning: iCCP") ||
      (type == QtDebugMsg && state.suppressDebug))) return;
  const char *level = "INFO";
  switch (type) {
  case QtDebugMsg: level = "DEBUG"; break;
  case QtWarningMsg: level = "WARNING"; break;
  case QtCriticalMsg: level = "CRITICAL"; break;
  case QtFatalMsg: level = "FATAL"; break;
  default: break;
  }
  const QByteArray line = (QDateTime::currentDateTime().toString("dd.MM.yyyy hh:mm:ss.zzz") +
      " " + QLatin1String(level) + ": " + redactUrls(msg) + '\n').toUtf8();
  if (writeToConsole) {
    std::fwrite(line.constData(), 1, size_t(line.size()), stderr);
    std::fflush(stderr);
  }
  if (!state.fileEnabled) return;
  QFile &file = state.file;
  if (!file.isOpen() && (file.fileName().isEmpty() ||
                         !file.open(QIODevice::WriteOnly | QIODevice::Append)))
    return;

  // Append starts at EOF. Use the tracked position instead of querying the
  // filesystem for every line, and reset before the next line as before.
  if (file.pos() >= qint64(maxLogFileSize) && !file.resize(0)) {
    file.close();
    return;
  }
  // Keep crash diagnostics visible and retry on the next message after errors.
  if (file.write(line) != line.size() || !file.flush()) file.close();
  // Returning from a QtFatalMsg handler lets Qt perform its normal fatal abort.
}

void LogFile::showLocation()
{
  QString fileName;
  {
    auto &state = logState();
    QMutexLocker lock(&state.mutex);
    fileName = state.file.fileName();
  }
  FileManager::showFile(fileName);
}
