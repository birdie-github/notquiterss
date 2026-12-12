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
#include <QCoreApplication>
#include "opmlexporter.h"

#include "feeds/feedsmodel.h"

#include <QDateTime>
#include <QFileDevice>
#include <QIODevice>
#include <QSet>
#include <QXmlStreamWriter>

namespace {
void writeBranch(QXmlStreamWriter &xml, const FeedsModel &model,
                 const QModelIndex &parent, QSet<int> &visitedFolders)
{
  const int rows = model.rowCount(parent);
  for (int row = 0; row < rows; ++row) {
    const QModelIndex index = model.index(row, 0, parent);
    if (model.isFolder(index)) {
      const int folderId = model.idByIndex(index);
      if (visitedFolders.contains(folderId)) continue;
      visitedFolders.insert(folderId);
      xml.writeStartElement(QStringLiteral("outline"));
      xml.writeAttribute(QStringLiteral("text"),
                         model.dataField(index, QStringLiteral("text")).toString());
      writeBranch(xml, model, index, visitedFolders);
      if (xml.hasError()) return;
      xml.writeEndElement();
    } else {
      xml.writeEmptyElement(QStringLiteral("outline"));
      xml.writeAttribute(QStringLiteral("text"),
                         model.dataField(index, QStringLiteral("text")).toString());
      xml.writeAttribute(QStringLiteral("type"), QStringLiteral("rss"));
      xml.writeAttribute(QStringLiteral("htmlUrl"),
                         model.dataField(index, QStringLiteral("htmlUrl")).toString());
      xml.writeAttribute(QStringLiteral("xmlUrl"),
                         model.dataField(index, QStringLiteral("xmlUrl")).toString());
    }
    if (xml.hasError()) return;
  }
}
} // namespace

bool OpmlExporter::write(QIODevice &output, const FeedsModel &model, QString *error)
{
  if (error) error->clear();
  QXmlStreamWriter xml(&output);
  xml.setAutoFormatting(true);
  xml.writeStartDocument();
  xml.writeStartElement(QStringLiteral("opml"));
  xml.writeAttribute(QStringLiteral("version"), QStringLiteral("2.0"));
  xml.writeStartElement(QStringLiteral("head"));
  xml.writeTextElement(QStringLiteral("title"), QCoreApplication::applicationName());
  xml.writeTextElement(QStringLiteral("dateModified"), QDateTime::currentDateTime().toString());
  xml.writeEndElement(); // </head>

  xml.writeStartElement(QStringLiteral("body"));
  QSet<int> visitedFolders;
  if (!xml.hasError())
    writeBranch(xml, model, QModelIndex(), visitedFolders);

  if (!xml.hasError()) {
    xml.writeEndElement(); // </body>
    xml.writeEndElement(); // </opml>
    xml.writeEndDocument();
  }

  if (xml.hasError()) {
    if (error) {
      const auto *fileDevice = qobject_cast<const QFileDevice *>(&output);
      if (fileDevice && fileDevice->error() != QFileDevice::NoError &&
          !fileDevice->errorString().isEmpty()) {
        *error = fileDevice->errorString();
      } else {
        *error = QCoreApplication::translate("OpmlExporter", "Could not write OPML XML.");
      }
    }
    return false;
  }
  return true;
}
