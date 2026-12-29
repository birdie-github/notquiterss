"""Check the parser's cross-feed SQL and index using SQLite."""
import re
import sqlite3
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def sql(path, start):
    text = (ROOT / path).read_text()
    block = text[text.index('"' + start):]
    return ''.join(re.findall(r'"([^"]*)"', re.match(r'(?:"[^"]*"\s*)+', block).group()))


INDEX = sql('src/database/database.cpp', 'CREATE INDEX IF NOT EXISTS idx_news_link')
LOOKUP = sql('src/feeds/update/parseobject.cpp', 'SELECT f.xmlUrl, f.htmlUrl FROM news n')


class CrossFeedTest(unittest.TestCase):
    def setUp(self):
        self.db = sqlite3.connect(':memory:')
        self.addCleanup(self.db.close)
        self.db.executescript("""
            CREATE TABLE feeds(id INTEGER PRIMARY KEY, xmlUrl TEXT, htmlUrl TEXT);
            CREATE TABLE news(feedId INTEGER, title TEXT, link_href TEXT, read INTEGER, deleted INTEGER);
            INSERT INTO feeds VALUES(1,'https://a.test/rss','https://a.test/');
            INSERT INTO feeds VALUES(2,'https://b.test/rss','https://b.test/');
            INSERT INTO news VALUES(1,'Shared title','https://a.test/News',0,0);
        """)
        self.db.execute(INDEX)

    def test_read_state(self):
        def matches(url='https://a.test/News', feed=2):
            return self.db.execute(LOOKUP, (url, feed)).fetchone()

        self.assertIsNone(matches())
        for state in (1, 2):
            self.db.execute('UPDATE news SET read=?', (state,))
            self.assertIsNotNone(matches())
            self.assertIsNone(matches(feed=1))
            self.assertIsNone(matches('https://b.test/News'))
            self.assertIsNone(matches('https://a.test/news'))
            self.assertIsNone(matches('https://a.test/News?ref=feed'))
        self.db.execute("UPDATE news SET title='Revised headline'")
        self.assertIsNotNone(matches())
        self.db.execute('UPDATE news SET deleted=1')
        self.assertIsNone(matches())
        self.db.execute("UPDATE news SET deleted=0, link_href=''")
        self.assertIsNone(matches(''))

    def test_index_upgrade(self):
        self.db.execute('DROP INDEX idx_news_link')
        self.db.execute("CREATE INDEX idx_news_read_link ON news(link_href, feedId) "
                        "WHERE read>0 AND deleted=0 AND link_href<>''")
        self.db.execute("INSERT INTO news VALUES(1,'Trash','https://a.test/old',2,1)")
        self.db.execute("INSERT INTO news VALUES(1,'Empty','',2,0)")
        for _ in range(2):
            self.db.execute(sql('src/database/database.cpp', 'DROP INDEX IF EXISTS idx_news_read_link'))
            self.db.execute(INDEX)
        indexes = {row[1] for row in self.db.execute('PRAGMA index_list(news)')}
        self.assertEqual(indexes, {'idx_news_link'})
        # Force an index scan to verify that unread and deleted links are indexed.
        rows = self.db.execute("SELECT count(*) FROM news INDEXED BY idx_news_link WHERE link_href<>''")
        self.assertEqual(rows.fetchone(), (2,))
        self.assertEqual(self.db.execute('PRAGMA integrity_check').fetchone(), ('ok',))

    def test_index(self):
        plan = self.db.execute('EXPLAIN QUERY PLAN ' + LOOKUP, ('https://a.test/News', 2))
        self.assertTrue(any('idx_news_link' in row[-1] for row in plan))


if __name__ == '__main__':
    unittest.main()
