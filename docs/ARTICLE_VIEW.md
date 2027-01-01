# Feed-only article viewer

The article pane uses QTextBrowser and QTextDocument. NotQuiteRSS no longer needs
QtWebKit or QtWebEngine. The viewer has no JavaScript engine, website navigation,
plugins, browser storage or browser tabs. Feed/category tabs remain reader views.
Existing database content and legacy database columns are retained.

The viewer supports Qt 6.2 or later and Qt 5.15.x. It uses libxml2 to parse
article HTML and Qt Widgets to display it. See [INSTALL.md](../INSTALL.md) for the
full dependency list and instructions for selecting a Qt version.

## Article content and presentation

Article HTML is parsed by libxml2 with network access disabled, then serialized
through an element/attribute allowlist. Scripts, stylesheets, frames, objects,
interactive form controls, SVG and MathML are excluded. Embedded media source
URLs become explicit external links. A small set of inline text styles remains.
Original stored HTML is never overwritten by normalization.

Qt rich text displays paragraphs, headings, emphasis, lists, tables, images and
links. It does not implement full browser HTML/CSS layout. The application's
article stylesheet is still configurable, within Qt's supported rich-text subset.
Existing article fonts, colors and zoom preferences remain; obsolete browser font
preferences have been removed. Known incompatible selectors in the old default
stylesheet are filtered when loading it, without rewriting the user's file.

Newspaper controls are application-generated links handled by the reader.
Updates rebuild the document from the current news model. Named article anchors
and character offsets preserve the viewport and text selection where possible;
positions inside a removed article necessarily fall back to a surviving position.
Formatting changes and late image arrivals also preserve the reading position.
Images scale to the available pane width; Ctrl+wheel and the zoom actions scale
text and images. Wide publisher tables may still require horizontal scrolling.

Article search highlights matches and Enter reveals the first match. Its mode is
selected using the small button at the left of the search box: Find in Article.
Selection/copy, image copying, printing, print preview and HTML/text export remain.
HTML export omits newspaper action links and resource-only application icons.

## Image loading

Global/per-feed image preferences retain their existing behavior. Publisher
images use a separate network manager: no feed credentials, cookies, Referer,
disk cache or SSL-error exceptions. HTTPS requests explicitly use the system CA
certificates and verify the peer. Redirects are limited to five, restricted to
HTTP(S), and may not downgrade HTTPS. Remote responses are buffered up to 16 MiB,
checked as raster images (up to 67,108,864 pixels), then decoded
by Qt and supplied as document resources. Requests time out after 30 seconds.
The document loader never falls back to arbitrary local files or website loads.

Failed images show a reason in the article. Oversized images show their
dimensions. Remote images offer **Open image in browser** and temporary
failures also offer **Retry**. For small images with a specified width or
height of 32 pixels or less, hover over the broken-image icon for details
and right-click for actions. Disabling images suppresses these messages.

Downloaded and inline images share one allowlist of PNG, JPEG, GIF, WebP,
BMP, AVIF and JPEG XL. Each format needs a matching Qt decoder. The reader
checks the detected format before requesting dimensions. A data URL must
also declare an allowed MIME subtype, such as `image/jxl` for JPEG XL.

For WebP support, install the image-format plugin for the Qt version used
to build the reader. Article image requests send `Accept: */*` to avoid
explicitly requesting WebP conversion. Servers can still return WebP. The
reader checks the actual image format regardless of the URL extension.
QMovie displays animation when supported by the installed decoder. Images and
animation data are held in memory for the current document and released when
those images leave the document.

Inline raster data URLs are limited to 8 MiB. Article input is limited to 4 MiB;
HTML traversal is limited to 128 levels and 50,000 nodes. Very large or unusual
content should be opened externally. The resource policy is not an OS sandbox:
permitted image loading contacts publisher servers and uses native image decoders.
Feed fetching/authentication and explicit downloads retain their existing behavior.

## Links and diagnostics

Web links open through the OS default browser. Mail links use the default mail
handler. Feed-provided custom protocols and local-file links are not dispatched.
Internal article anchors scroll within the pane. Only application-generated
newspaper controls may use the app action scheme.

Image diagnostics remain opt-in and work independently of the renderer. Start a
fresh application process with --debug for console output, or set
IMAGE_DEBUG=1 for image diagnostics through the configured file logger.
With neither enabled, these diagnostics are silent. They
report TLS configuration, resource permission, HTTP results and decoding failures.

## Manual checks after building

- Check single-article and newspaper layouts, including title/date/author colors,
  large images, relative links, local anchors, lists, tables and right-to-left text.
- Exercise read/star/label/delete, filtered categories, sorting and newly arrived
  articles while scrolled midway through a newspaper; check position and selection.
- Toggle images in both layouts, including inherited/per-feed overrides; change
  articles while downloads are pending and check that old results do not appear.
- Check a 404, an oversized JPEG and a temporary 503 followed by a valid image.
  Only the 503 should offer Retry. Check that retry replaces the error with the
  image, that opening the image still works after scrolling and zooming, and
  that a missing 16×16 icon shows a tooltip without expanding the line.
- Check JPEG, PNG, WebP and animated GIF with the installed Qt image handlers.
- Exercise article search, selection/copy, image copy, zoom, print/preview,
  HTML/text export and feed/category tabs. Use Save Image As on an animated
  GIF and check that the saved file still plays all frames.
- Confirm ordinary, middle-clicked and context-menu links open externally, while
  in-article anchors stay local. Try Save Link As on a downloadable link.
- Try HTML with script, iframe, meta refresh, object, file URLs, CSS URLs and forged
  app action links: it must neither navigate nor execute application actions.
- Confirm the database's original content remains intact after viewing articles.
