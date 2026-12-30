#include "switchboard_tests.h"

void SwitchboardTests::markdownNeverLoadsRemoteImages() {
    Theme theme(QDir::tempPath() + "/sb-no-theme");
    Markdown md(&theme);
    const QString html = md.render("![x](https://evil.example/t.png) ![r][ref] ![a [b] c](http://e.example/n.png) "
                                   "<img src=\"https://evil.example/u.png\"> <table background=\"http://e.example/b\">\n\n"
                                   "```\n![kept](as-code)\n```\n\n[ref]: http://evil.example/r.png\n",
                                   14);
    QVERIFY(!html.contains("<img", Qt::CaseInsensitive));
    QVERIFY(!html.contains("background=\"http", Qt::CaseInsensitive)); // shown as text, not markup
    QVERIFY(html.contains("href=\"https://evil.example/t.png\""));
    QVERIFY(html.contains("![kept](as-code)")); // code is left alone
    // the same through segments() and the documents the transcript is filled with: prose is
    // guarded, code is plain text; no image in them
    for (const QVariant &s : md.segments("![x](https://evil.example/t.png) <img src=\"https://evil.example/u.png\">\n\n"
                                         "```html\n<img src=\"https://evil.example/c.png\">\n```\n",
                                         14)) {
        const QVariantMap m = s.toMap();
        QTextDocument doc;
        Markdown::put(&doc, m["kind"] == "code" ? md.codeDocument(m["code"].toString(), m["lang"].toString())
                                                : md.proseDocument(m["md"].toString(), 14));
        QVERIFY(!doc.isEmpty());
        QVERIFY(!doc.toHtml().contains("<img", Qt::CaseInsensitive));
        for (QTextBlock b = doc.begin(); b.isValid(); b = b.next())
            for (auto it = b.begin(); !it.atEnd(); ++it)
                QVERIFY(!it.fragment().charFormat().isImageFormat());
    }
}

void SwitchboardTests::markdownHeadingsUsePixelSizes() {
    Theme theme(QDir::tempPath() + "/sb-no-theme");
    Markdown md(&theme);
    QTextDocument doc;
    doc.setHtml(md.render("# One\n\n## Two\n\nbody", 14));
    QCOMPARE(doc.begin().begin().fragment().charFormat().intProperty(QTextFormat::FontPixelSize), 21);
    QCOMPARE(doc.begin().next().begin().fragment().charFormat().intProperty(QTextFormat::FontPixelSize), 18);
}

// An agent naming a chat by its id links to it, shown by its title in the accent colour:
// in prose and inline code; not in code blocks, links, paths and branches, nor for ids the
// app doesn't know. New titles re-render.
void SwitchboardTests::markdownLinksChatIds() {
    Theme theme(QDir::tempPath() + "/sb-no-theme");
    Markdown md(&theme);
    md.setChatTitles({{"t1b35c7a398", "Fix Android JDK setup"}, {"t352ba40e61", "Replace token button"}});
    const QString html = md.render("Waiting on the fixer `t1b35c7a398` and the implementer t352ba40e61. "
                                   "Branch sb/t352ba40e61, unknown t0000000000, [named](https://x.example/t1b35c7a398), "
                                   "`swbctl log --thread=t1b35c7a398`, file t352ba40e61.json, **bold t352ba40e61**.\n\n"
                                   "    t1b35c7a398 in indented code\n",
                                   14);
    QTextDocument doc;
    doc.setHtml(html);
    const QString plain = doc.toPlainText();
    QVERIFY2(plain.contains("fixer Fix Android JDK setup and the implementer Replace token button."), qPrintable(plain));
    QVERIFY(plain.contains("sb/t352ba40e61") && plain.contains("t0000000000") && plain.contains("t1b35c7a398 in indented code"));
    QVERIFY2(plain.contains("--thread=t1b35c7a398") && plain.contains("t352ba40e61.json"), qPrintable(plain)); // (code and file names as written)
    QVERIFY(plain.contains("bold Replace token button"));
    QVERIFY(html.contains("href=\"chat:t1b35c7a398\"") && html.contains("href=\"chat:t352ba40e61\""));
    QCOMPARE(html.count("href=\"chat:"), 3);
    QVERIFY(html.contains("href=\"https://x.example/t1b35c7a398\""));
    bool accent = false, bold = false;
    for (QTextBlock b = doc.begin(); b.isValid(); b = b.next())
        for (auto it = b.begin(); !it.atEnd(); ++it)
            if (it.fragment().text() == "Fix Android JDK setup") {
                accent = it.fragment().charFormat().foreground().color() == QColor(theme.accent());
                QVERIFY(!it.fragment().charFormat().background().style() || it.fragment().charFormat().background().color().alpha() == 0);
                QVERIFY(!it.fragment().charFormat().font().fixedPitch()); // (out of the code chip)
            } else if (it.fragment().text() == "Replace token button" && it.fragment().charFormat().fontWeight() >= QFont::Bold) {
                bold = true; // (a link keeps the emphasis around it)
            }
    QVERIFY(accent && bold);
    QSignalSpy changed(&md, &Markdown::changed);
    md.setChatTitles({{"t1b35c7a398", "Fix Android JDK setup"}, {"t352ba40e61", "Replace token button"}});
    QCOMPARE(changed.count(), 0); // the same titles: nothing to redo
    md.setChatTitles({{"t1b35c7a398", "Android SDK"}});
    QCOMPARE(changed.count(), 1);
    QVERIFY(md.renderCached("see `t1b35c7a398`", 14).contains("Android SDK"));
}

// Plain text (a todo) with known chats' ids as links showing their titles (chatLinked,
// StyledText) or just the titles (chatTitled): the rest escaped, unknown ids, paths,
// branches, flags and file names left as written, and titles escaped too.
void SwitchboardTests::markdownChatLinkedPlain() {
    Theme theme(QDir::tempPath() + "/sb-no-theme");
    Markdown md(&theme);
    const QString todo = "t07cb27175a: fix <a> & b\nthen t0000000000, sb/t07cb27175a, t07cb27175a.json, --thread=t07cb27175a, xt07cb27175a";
    QCOMPARE(md.chatTitled(todo), todo); // (no titles yet: nothing to swap)
    QCOMPARE(md.chatLinked("a < b"), QString("a &lt; b"));
    md.setChatTitles({{"t07cb27175a", "Fix chat <follow> & co"}});
    const QString linked = md.chatLinked(todo);
    QCOMPARE(linked.count("href=\"chat:"), 1);
    QVERIFY2(linked.startsWith("<a href=\"chat:t07cb27175a\">Fix chat &lt;follow&gt; &amp; co</a>: fix &lt;a&gt; &amp; b<br>then t0000000000, "),
             qPrintable(linked));
    QCOMPARE(md.chatLinked("a    b c"), QString("a&nbsp;&nbsp;&nbsp; b c")); // (StyledText would collapse the run)
    QVERIFY(linked.endsWith("sb/t07cb27175a, t07cb27175a.json, --thread=t07cb27175a, xt07cb27175a"));
    QCOMPARE(md.chatTitled(todo), QString("Fix chat <follow> & co: fix <a> & b\nthen t0000000000, sb/t07cb27175a, t07cb27175a.json, "
                                          "--thread=t07cb27175a, xt07cb27175a"));
    QCOMPARE(md.chatTitled("t07cb27175a and t07cb27175a"), QString("Fix chat <follow> & co and Fix chat <follow> & co"));
}

// A question's text: artifact links and known chats' ids are links, all the rest is as written.
void SwitchboardTests::markdownLinkedPlain() {
    Theme theme(QDir::tempPath() + "/sb-no-theme");
    Markdown md(&theme);
    md.setChatTitles({{"t07cb27175a", "Fix chat follow"}});
    QCOMPARE(md.linked("Read [the <plan>](artifact:ar_ffc7b4a9ae) & **t07cb27175a**\n[x](https://e.com)", {}),
             QString("Read <a href=\"artifact:ar_ffc7b4a9ae\">the &lt;plan&gt;</a> &amp; **<a href=\"chat:t07cb27175a\">Fix chat follow</a>**<br>[x](https://e.com)"));
    QCOMPARE(md.linked("[a](artifact://AR_FFC7B4A9AE/)[](artifact:ar_0000000001)", {}),
             QString("<a href=\"artifact:ar_ffc7b4a9ae\">a</a><a href=\"artifact:ar_0000000001\">ar_0000000001</a>"));
    for (const char *odd : {"[x](artifact:ar_12)", "[x](artifact:ar_ffc7b4a9ae?v=1)", "artifact:ar_ffc7b4a9ae", "[x](javascript:alert(1))"})
        QCOMPARE(md.linked(odd, {}), QString(odd));
    QCOMPARE(md.linked(QString("a\n - b\n  c\td") + QChar(QChar::LineSeparator) + "e", {}),
             QString("a<br>&nbsp;- b<br>&nbsp; c&nbsp;&nbsp;&nbsp; d<br>e"));
    QCOMPARE(md.linked("Is [it](artifact:ar_0000000001) ready?", {}), QString("Is <a href=\"artifact:ar_0000000001\">it</a> ready?"));
}

// An artifact link says the artifact's own title; one the open project doesn't list keeps the agent's words.
void SwitchboardTests::artifactLinksSayTheTitle() {
    const QVariantList arts{QVariantMap{{"id", "ar_ffc7b4a9ae"}, {"title", "Mistral  provider [v2]"}}, QVariantMap{{"id", "ar_0000000002"}, {"title", ""}}};
    const QString text = "See [the plan](artifact:ar_ffc7b4a9ae), [it](artifact:ar_0000000002) and [notes](artifact:ar_0000000003).";
    QCOMPARE(Mentions::named(text, arts), QString("See Mistral provider [v2], it and notes."));
    Theme theme(QDir::tempPath() + "/sb-no-theme");
    QCOMPARE(Markdown(&theme).linked(text, arts),
             QString("See <a href=\"artifact:ar_ffc7b4a9ae\">Mistral provider [v2]</a>, <a href=\"artifact:ar_0000000002\">it</a> and <a href=\"artifact:ar_0000000003\">notes</a>."));
    QCOMPARE(Mentions::named("[](artifact:ar_0000000003) a < b", {}), QString("ar_0000000003 a < b"));
    QCOMPARE(Mentions::named("no links", arts), QString("no links"));
}

// Text rendered before the titles arrive is re-rendered with them: revision goes up, and
// what QML binds on (render, renderCached, chatLinked) now shows the title.
void SwitchboardTests::markdownRevisionRebindsTitles() {
    Theme theme(QDir::tempPath() + "/sb-no-theme");
    Markdown md(&theme);
    const QString text = "the implementer (t07cb27175a) is building";
    QVERIFY(md.renderCached(text, 14).contains("(t07cb27175a)"));
    const int before = md.revision();
    md.setChatTitles({{"t07cb27175a", "Fix chat follow"}});
    QVERIFY(md.revision() > before);
    QVERIFY(md.renderCached(text, 14).contains("Fix chat follow"));
    QVERIFY(md.render(text, 14).contains("href=\"chat:t07cb27175a\""));
    QVERIFY(md.chatLinked(text).contains(">Fix chat follow<"));
}

// ---- code blocks: splitting an answer, highlighting, copying ----

void SwitchboardTests::segmentsSplitClosedFences() {
    QCOMPARE(segmentSummary(Markdown::split("Intro\n\n```go\nfunc main() {}\n```\n\nAfter")),
             QString("md:Intro\n | code[go]:func main() {} | md:\nAfter"));
    // no fence: one prose segment; blank prose between two blocks is dropped
    QCOMPARE(segmentSummary(Markdown::split("Just *text*")), QString("md:Just *text*"));
    QCOMPARE(segmentSummary(Markdown::split("```sh\na\n```\n\n```\nb\n```\n")), QString("code[bash]:a | code[]:b"));
    // the code is exact: inner blank lines and indentation kept, no final newline
    QCOMPARE(Markdown::split("```py\nif x:\n\n    y()\n```").first().text, QString("if x:\n\n    y()"));
    QCOMPARE(segmentSummary(Markdown::split("```go\r\nx\r\n```\r\n")), QString("code[go]:x"));
    // info strings: aliases and decorations
    QCOMPARE(Markdown::split("``` {.python}\nx\n```").first().lang, QString("python"));
    QCOMPARE(Markdown::split("```ts:src/app.ts\nx\n```").first().lang, QString("typescript"));
}

void SwitchboardTests::segmentsHandleUnterminatedFences() {
    // finished message: an unclosed fence runs to the end
    auto s = Markdown::split("Text\n```bash\necho hi\n");
    QCOMPARE(segmentSummary(s), QString("md:Text | code[bash,open]:echo hi"));
    // streaming: the open block shows as code at once, the partial line included
    QCOMPARE(segmentSummary(Markdown::split("Text\n```bash\necho h", true)), QString("md:Text | code[bash,open]:echo h"));
    // a fence line still arriving is held back (no flip from prose to code, no label flicker)
    QCOMPARE(segmentSummary(Markdown::split("Text\n```py", true)), QString("md:Text"));
    QCOMPARE(segmentSummary(Markdown::split("Text\n``", true)), QString("md:Text"));
    QCOMPARE(segmentSummary(Markdown::split("Text\n`code` here", true)), QString("md:Text\n`code` here"));
    // a closing fence still arriving is held back too: the block stays open, without it
    QCOMPARE(segmentSummary(Markdown::split("```go\nx := 1\n``", true)), QString("code[go,open]:x := 1"));
    QCOMPARE(segmentSummary(Markdown::split("```go\nx := 1\n```", true)), QString("code[go,open]:x := 1"));
    QCOMPARE(segmentSummary(Markdown::split("```go\nx := 1\n```\n", true)), QString("code[go]:x := 1"));
    // not streaming, the same text is final
    QCOMPARE(segmentSummary(Markdown::split("```go\nx := 1\n```")), QString("code[go]:x := 1"));
}

void SwitchboardTests::segmentsHandleNestedBackticksAndTildes() {
    // a longer fence holds shorter ones
    QCOMPARE(segmentSummary(Markdown::split("````markdown\n```js\nx\n```\n````\nend")),
             QString("code[markdown]:```js\nx\n``` | md:end"));
    // ```inline``` is inline code, not a fence
    QCOMPARE(segmentSummary(Markdown::split("```inline``` text")), QString("md:```inline``` text"));
    // tildes, and backticks inside a tilde fence
    QCOMPARE(segmentSummary(Markdown::split("~~~python\nprint(1)\n~~~")), QString("code[python]:print(1)"));
    QCOMPARE(segmentSummary(Markdown::split("~~~\n```\nstill code\n~~~")), QString("code[]:```\nstill code"));
    // a shorter closing run is content
    QCOMPARE(segmentSummary(Markdown::split("````\na\n```\n````")), QString("code[]:a\n```"));
    // fences in a blockquote stay in the prose
    QCOMPARE(Markdown::split("> ```\n> x\n> ```").size(), 1);
}

void SwitchboardTests::segmentsHandleIndentedCode() {
    QCOMPARE(segmentSummary(Markdown::split("Para\n\n    $ make\n\n    $ run\n\nAfter")),
             QString("md:Para\n | code[]:$ make\n\n$ run | md:\nAfter"));
    // indentation inside a paragraph or a list is not code
    QCOMPARE(Markdown::split("Para\n    still para").size(), 1);
    QCOMPARE(Markdown::split("1. Step\n\n    more of the step").size(), 1);
    // a fence in a list item (indented up to three spaces) is lifted out and dedented
    QCOMPARE(segmentSummary(Markdown::split("1. Run:\n   ```bash\n   make\n     -j4\n   ```\n2. Done")),
             QString("md:1. Run: | code[bash]:make\n  -j4 | md:2. Done"));
    // four spaces is not a fence (here: indented code containing backticks)
    QCOMPARE(segmentSummary(Markdown::split("x\n\n    ```\n    y")), QString("md:x\n | code[]:```\ny"));
}

void SwitchboardTests::segmentsCarryEveryRole() {
    Theme theme(QDir::tempPath() + "/sb-no-theme");
    Markdown md(&theme);
    const QVariantList list = md.segments("Hi **there**\n\n```json\n{\"a\": 1}\n```\n", 14);
    QCOMPARE(list.size(), 2);
    for (const QVariant &v : list)
        for (const char *role : {"kind", "md", "keep", "lang", "label", "code", "closed", "lines"})
            QVERIFY2(v.toMap().contains(role), role);
    QCOMPARE(list[0].toMap()["kind"].toString(), QString("md"));
    QCOMPARE(list[0].toMap()["md"].toString(), QString("Hi **there**\n"));
    QVERIFY(list[0].toMap()["keep"].toBool());
    QCOMPARE(list[1].toMap()["kind"].toString(), QString("code"));
    QCOMPARE(list[1].toMap()["code"].toString(), QString("{\"a\": 1}"));
    QCOMPARE(list[1].toMap()["lines"].toInt(), 1);
}

void SwitchboardTests::highlighterEscapesHostileCode() {
    Theme theme(QDir::tempPath() + "/sb-no-theme");
    Markdown md(&theme);
    const QString code = "<script>alert(\"x\")</script> & 'q' <img src=https://evil.example/t.png>\n"
                         "<a href=\"javascript:alert(1)\">x</a> &amp; </p><p style=\"color:red\">";
    for (const QString lang : {"html", "", "bash", "python", "markdown", "diff", "<b>bold</b>"}) {
        const QString html = md.highlight(code, lang);
        QVERIFY2(!html.contains("<script", Qt::CaseInsensitive), qPrintable(lang));
        QVERIFY2(!html.contains("<img", Qt::CaseInsensitive), qPrintable(lang));
        QVERIFY2(!html.contains("<a ", Qt::CaseInsensitive), qPrintable(lang));
        QVERIFY2(html.contains("&lt;script&gt;"), qPrintable(lang + ": " + html));
        // every & starts one of the four escapes
        QVERIFY2(!html.contains(QRegularExpression("&(?!(lt|gt|amp|quot);)")), qPrintable(lang + ": " + html));
        QTextDocument doc;
        doc.setHtml(html);
        QCOMPARE(doc.toPlainText(), code); // exactly the code, nothing interpreted
        QVERIFY(doc.allFormats().size() > 0);
        for (QTextBlock b = doc.begin(); b.isValid(); b = b.next())
            for (auto it = b.begin(); !it.atEnd(); ++it)
                QVERIFY(!it.fragment().charFormat().isAnchor() && !it.fragment().charFormat().isImageFormat());
    }
    // a hostile language name is cleaned up (and QML shows it as plain text)
    QCOMPARE(Highlight::languageId("<img src=x onerror=alert(1)>"), QString("img"));
    // empty lines survive, so line numbers and copying line up
    QTextDocument doc;
    doc.setHtml(md.highlight("a\n\n\nb\n", "go"));
    QCOMPARE(doc.toPlainText(), QString("a\n\n\nb\n"));
}

void SwitchboardTests::highlighterKnowsLanguages() {
    auto go = kindsOf("package main\n\nfunc main() {\n\tfmt.Println(\"hi\", 42, nil) // say hi\n}\ntype Server struct{}", "go");
    QCOMPARE(go["package"], QString("keyword"));
    QCOMPARE(go["main"], QString("function"));
    QCOMPARE(go["Println"], QString("function"));
    QCOMPARE(go["\"hi\""], QString("string"));
    QCOMPARE(go["42"], QString("number"));
    QCOMPARE(go["nil"], QString("constant"));
    QCOMPARE(go["// say hi"], QString("comment"));
    QCOMPARE(go["Server"], QString("type"));

    auto py = kindsOf("@dataclass\nclass Foo:\n    def bar(self, x=1):\n        return f\"{x}\"  # done\n"
                      "\"\"\"doc\nstring\"\"\"\nNone",
                      "py");
    QCOMPARE(py["@dataclass"], QString("meta"));
    QCOMPARE(py["class"], QString("keyword"));
    QCOMPARE(py["Foo"], QString("type"));
    QCOMPARE(py["bar"], QString("function"));
    QCOMPARE(py["f\"{x}\""], QString("string"));
    QCOMPARE(py["# done"], QString("comment"));
    QCOMPARE(py["\"\"\"doc\nstring\"\"\""], QString("string"));
    QCOMPARE(py["None"], QString("constant"));

    auto sh = kindsOf("export PATH=$HOME/bin  # set\nsudo apt install -y git | grep \"ok\"\nFOO=1 make ${TARGET}",
                      "bash");
    QCOMPARE(sh["export"], QString("keyword"));
    QCOMPARE(sh["PATH"], QString("variable"));
    QCOMPARE(sh["$HOME"], QString("variable"));
    QCOMPARE(sh["# set"], QString("comment"));
    QCOMPARE(sh["sudo"], QString("function"));
    QCOMPARE(sh["apt"], QString("function"));
    QVERIFY(!sh.contains("install"));
    QCOMPARE(sh["-y"], QString("attribute"));
    QCOMPARE(sh["grep"], QString("function"));
    QCOMPARE(sh["\"ok\""], QString("string"));
    QCOMPARE(sh["FOO"], QString("variable"));
    QCOMPARE(sh["make"], QString("function"));
    QCOMPARE(sh["${TARGET}"], QString("variable"));

    auto console = kindsOf("$ ls -la\nfile.txt\nuser@box:~/src$ go test ./...", "console");
    QCOMPARE(console["$"], QString("prompt"));
    QCOMPARE(console["ls"], QString("function"));
    QCOMPARE(console["-la"], QString("attribute"));
    QVERIFY(!console.contains("file.txt")); // output stays plain
    QCOMPARE(console["user@box:~/src$"], QString("prompt"));

    auto json = kindsOf("{\"name\": \"x\", \"n\": -1.5e3, \"ok\": true, \"z\": null}", "json");
    QCOMPARE(json["\"name\""], QString("property"));
    QCOMPARE(json["\"x\""], QString("string"));
    QCOMPARE(json["1.5e3"], QString("number"));
    QCOMPARE(json["true"], QString("constant"));
    QCOMPARE(json["null"], QString("constant"));

    auto diff = kindsOf("--- a/f.go\n+++ b/f.go\n@@ -1,2 +1,2 @@ func x()\n-old\n+new\n ctx", "diff");
    QCOMPARE(diff["--- a/f.go"], QString("meta"));
    QCOMPARE(diff["@@ -1,2 +1,2 @@"], QString("hunk"));
    QCOMPARE(diff["-old"], QString("deleted"));
    QCOMPARE(diff["+new"], QString("inserted"));
    QVERIFY(!diff.contains(" ctx"));

    auto yaml = kindsOf("name: app\nport: 8080\non: [push]\n# c\nrun: |\n  echo hi: there\nenabled: yes\n- &x item", "yaml");
    QCOMPARE(yaml["name"], QString("property"));
    QCOMPARE(yaml["8080"], QString("number"));
    QCOMPARE(yaml["# c"], QString("comment"));
    QCOMPARE(yaml["|"], QString("meta"));
    QCOMPARE(yaml["echo hi: there"], QString("string")); // a block scalar is not keys
    QCOMPARE(yaml["yes"], QString("constant"));
    QCOMPARE(yaml["&x"], QString("variable"));

    auto toml = kindsOf("[server]\nport = 8080\nname = \"x\" # c\non = true", "toml");
    QCOMPARE(toml["[server]"], QString("type"));
    QCOMPARE(toml["port"], QString("property"));
    QCOMPARE(toml["\"x\""], QString("string"));
    QCOMPARE(toml["# c"], QString("comment"));
    QCOMPARE(toml["true"], QString("constant"));

    auto env = kindsOf("# env\nexport DB_URL=\"postgres://x\"\nPORT=8080\n[core]\nname = ${USER}", "env");
    QCOMPARE(env["# env"], QString("comment"));
    QCOMPARE(env["DB_URL"], QString("property"));
    QCOMPARE(env["8080"], QString("number"));
    QCOMPARE(env["[core]"], QString("type"));
    QCOMPARE(env["${USER}"], QString("variable"));

    auto docker = kindsOf("FROM golang:1.22 AS build\n# c\nRUN go build -o /app ./...\nENV X=1", "Dockerfile");
    QCOMPARE(docker["FROM"], QString("keyword"));
    QCOMPARE(docker["AS"], QString("keyword"));
    QCOMPARE(docker["RUN"], QString("keyword"));
    QCOMPARE(docker["go"], QString("function"));
    QCOMPARE(docker["# c"], QString("comment"));

    auto sql = kindsOf("SELECT id, count(*) FROM users WHERE name = 'o''neil' -- c\n/* b */ LIMIT 10", "sql");
    QCOMPARE(sql["SELECT"], QString("keyword"));
    QCOMPARE(sql["FROM"], QString("keyword"));
    QCOMPARE(sql["count"], QString("function"));
    QCOMPARE(sql["'o''neil'"], QString("string"));
    QCOMPARE(sql["-- c"], QString("comment"));
    QCOMPARE(sql["/* b */"], QString("comment"));
    QCOMPARE(sql["10"], QString("number"));

    auto cpp = kindsOf("#include <QString>\nclass Foo : public QObject {\n  int n = 0x1F; // c\n  MAX_SIZE;\n};", "c++");
    QCOMPARE(cpp["#include"], QString("meta"));
    QCOMPARE(cpp["<QString>"], QString("string"));
    QCOMPARE(cpp["Foo"], QString("type"));
    QCOMPARE(cpp["QObject"], QString("type"));
    QCOMPARE(cpp["int"], QString("type"));
    QCOMPARE(cpp["0x1F"], QString("number"));
    QCOMPARE(cpp["MAX_SIZE"], QString("constant"));

    auto qml = kindsOf("import QtQuick\nRectangle {\n    id: root\n    color: Ui.bg\n    function f() {}\n}", "qml");
    QCOMPARE(qml["import"], QString("keyword"));
    QCOMPARE(qml["Rectangle"], QString("type"));
    QCOMPARE(qml["id"], QString("property"));
    QCOMPARE(qml["color"], QString("property"));
    QCOMPARE(qml["f"], QString("function"));

    auto ts = kindsOf("const x: number = await fetch(`/api/${id}`)\ninterface User { name: string }", "ts");
    QCOMPARE(ts["const"], QString("keyword"));
    QCOMPARE(ts["number"], QString("type"));
    QCOMPARE(ts["fetch"], QString("function"));
    QCOMPARE(ts["`/api/${id}`"], QString("string"));
    QCOMPARE(ts["User"], QString("type"));

    auto rust = kindsOf("#[derive(Debug)]\nfn main() { let s: &'static str = \"x\"; println!(\"{}\", s); }", "rs");
    QCOMPARE(rust["#[derive(Debug)]"], QString("meta"));
    QCOMPARE(rust["fn"], QString("keyword"));
    QCOMPARE(rust["main"], QString("function"));
    QCOMPARE(rust["'static"], QString("type"));
    QCOMPARE(rust["str"], QString("type"));
    QCOMPARE(rust["println"], QString("function"));

    auto java = kindsOf("@Override\npublic String name() { return \"x\"; }", "java");
    QCOMPARE(java["@Override"], QString("meta"));
    QCOMPARE(java["String"], QString("type"));
    QCOMPARE(java["name"], QString("function"));
    auto kotlin = kindsOf("data class User(val name: String)\nfun main() = println(\"\"\"hi\"\"\")", "kotlin");
    QCOMPARE(kotlin["data"], QString("keyword"));
    QCOMPARE(kotlin["User"], QString("type"));
    QCOMPARE(kotlin["main"], QString("function"));
    QCOMPARE(kotlin["\"\"\"hi\"\"\""], QString("string"));

    auto html = kindsOf("<!DOCTYPE html>\n<a href=\"x\" hidden>t &amp; u</a><!-- c -->", "html");
    QCOMPARE(html["<!DOCTYPE html>"], QString("meta"));
    QCOMPARE(html["<a"], QString("tag"));
    QCOMPARE(html["href"], QString("attribute"));
    QCOMPARE(html["\"x\""], QString("string"));
    QCOMPARE(html["&amp;"], QString("constant"));
    QCOMPARE(html["</a>"], QString("tag"));
    QCOMPARE(html["<!-- c -->"], QString("comment"));

    auto mdk = kindsOf("# Title\n- item with `code` and [a link](http://x)\n> quote", "md");
    QCOMPARE(mdk["# Title"], QString("heading"));
    QCOMPARE(mdk["-"], QString("keyword"));
    QCOMPARE(mdk["`code`"], QString("string"));
    QCOMPARE(mdk["(http://x)"], QString("property"));
    QCOMPARE(mdk["> quote"], QString("comment"));

    // unknown languages get the generic rules only
    auto zig = kindsOf("const x = \"s\"; // c\nfoo(1) # hash\nwhile true", "zig");
    QCOMPARE(zig["\"s\""], QString("string"));
    QCOMPARE(zig["// c"], QString("comment"));
    QCOMPARE(zig["foo"], QString("function"));
    QCOMPARE(zig["1"], QString("number"));
    QVERIFY(!zig.contains("# hash")); // # is too often not a comment
    QCOMPARE(zig["true"], QString("constant"));
    QVERIFY(!zig.contains("while")); // no keyword guessing
    QVERIFY(!Highlight::isKnown("zig"));
    QVERIFY(Highlight::isKnown(Highlight::languageId("Dockerfile")));
}

void SwitchboardTests::highlighterPaintsDiffLines() {
    Theme theme(QDir::tempPath() + "/sb-no-theme");
    Markdown md(&theme);
    QTextDocument doc;
    doc.setHtml(md.highlight("@@ -1 +1 @@\n-old\n+new\n same", "diff"));
    QCOMPARE(doc.blockCount(), 4);
    const QColor none = doc.begin().blockFormat().background().color();
    const QColor removed = doc.begin().next().blockFormat().background().color();
    const QColor added = doc.begin().next().next().blockFormat().background().color();
    QVERIFY(removed != added && removed != none && added != none);
    QVERIFY(added.green() > added.red());
    QCOMPARE(doc.lastBlock().blockFormat().hasProperty(QTextFormat::BackgroundBrush), false);
    // a collapsed block renders only its first lines; a streaming one its last
    doc.setHtml(md.highlight("1\n2\n3\n4\n5", "", 2));
    QCOMPARE(doc.toPlainText(), QString("1\n2"));
    doc.setHtml(md.highlight("1\n2\n3\n4\n5", "", -2));
    QCOMPARE(doc.toPlainText(), QString("4\n5"));
}

void SwitchboardTests::highlighterKeepsColoursReadable() {
    // the "white" theme: greys only, and a muted colour that barely shows on the surface
    const auto p = Highlight::Palette::make(QColor("#f5f5f5"), QColor("#000000"), QColor("#c0c0c0"), QColor("#2a2a2a"),
                                            QColor("#3a3a3a"), QColor("#4a4a4a"), QColor("#4a4a4a"),
                                            QColor("#1a1a1a"), QColor("#2e2e2e"), QColor("#3e3e3e"));
    auto ratio = [](const QColor &a, const QColor &b) {
        auto lum = [](const QColor &c) {
            auto l = [](double v) { return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); };
            return .2126 * l(c.redF()) + .7152 * l(c.greenF()) + .0722 * l(c.blueF());
        };
        double x = lum(a), y = lum(b);
        return (qMax(x, y) + .05) / (qMin(x, y) + .05);
    };
    QVERIFY(ratio(p.color[Highlight::Comment], QColor("#f5f5f5")) >= 3.2);
    // catppuccin latte's yellow on its own surface
    const auto latte = Highlight::Palette::make(QColor("#e3e4e8"), QColor("#4c4f69"), QColor("#9ca0b0"),
                                                QColor("#d20f39"), QColor("#40a02b"), QColor("#df8e1d"),
                                                QColor("#d84e2b"), QColor("#1e66f5"), QColor("#ea76cb"),
                                                QColor("#179299"));
    for (int k = Highlight::Keyword; k < Highlight::KindCount; ++k)
        QVERIFY2(ratio(latte.color[k], QColor("#e3e4e8")) >= (k == Highlight::Comment || k == Highlight::Prompt ? 3.2 : 4.0),
                 Highlight::kindName(Highlight::Kind(k)));
}

void SwitchboardTests::highlighterCapsItsWork() {
    // one enormous line: shown plain, no tokens, quickly
    QString line;
    for (int i = 0; i < 100000; ++i)
        line += "f(\"a\") ";
    QElapsedTimer timer;
    timer.start();
    QVERIFY(Highlight::tokenize(line, "js").isEmpty());
    // shown cut short (layout would stall), escaped, with a note of what's left
    const QString html = Highlight::toHtml("<script>" + line, "js", Highlight::Palette{});
    QVERIFY(html.contains("&lt;script&gt;"));
    QVERIFY(html.size() < Highlight::MaxLine * 8);
    QVERIFY(html.contains("more characters"));
    // a lot of code: only the first MaxChars are tokenized; the rest is plain but escaped
    QString many;
    while (many.size() < 3 * Highlight::MaxChars)
        many += "let x = foo(\"bar\") /* c */ // d\n";
    many += "<script>alert(1)</script>";
    const auto tokens = Highlight::tokenize(many, "js");
    QVERIFY(!tokens.isEmpty());
    for (const auto &t : tokens)
        QVERIFY(t.start + t.length <= Highlight::MaxChars);
    const QString big = Highlight::toHtml(many, "js", Highlight::Palette{});
    QVERIFY(big.contains("&lt;script&gt;alert(1)&lt;/script&gt;"));
    // unterminated constructs and nasty inline markdown stay linear
    Highlight::tokenize(QString("/*") + QString(Highlight::MaxChars, u'x'), "c");
    Highlight::tokenize(QString(1999, u'`').replace(0, 1, "a") + "\n" + QString("](").repeated(999), "md");
    Highlight::tokenize(QString("\"").repeated(Highlight::MaxChars), "python");
    Highlight::tokenize(QString("<a b=").repeated(20000), "html");
    Highlight::tokenize(QString("key: ").repeated(400) + "\n", "yaml");
    QVERIFY2(timer.elapsed() < 1500, qPrintable(QString::number(timer.elapsed()) + " ms"));
}

// Review fixes: linear scanning, plain text, labels, caching, nested lists, structure chars.

void SwitchboardTests::highlighterStaysLinear() {
    auto timed = [](const QString &code, const QString &lang) { // (the time it ran: cpuMicros)
        const qint64 t0 = cpuMicros();
        const auto tokens = Highlight::tokenize(code, lang);
        return QPair<qint64, QList<Highlight::Token>>((cpuMicros() - t0) / 1000, tokens);
    };
    // a string that ends on a very long line: the rest of that line stays plain
    const QString bash = "echo \"a\n\"" + QString("${x}").repeated(25000);
    auto [bashMs, bashTokens] = timed(bash, "bash");
    QVERIFY2(bashMs < 50, qPrintable(QString::number(bashMs) + " ms"));
    QVERIFY(bashTokens.last().start < 12);
    // a comment that ends on a very long line of attributes
    const QString rust = "/*\n*/" + QString("#[]").repeated(33000);
    auto [rustMs, rustTokens] = timed(rust, "rust");
    QVERIFY2(rustMs < 50, qPrintable(QString::number(rustMs) + " ms"));
    QCOMPARE(rustTokens.size(), 1);
    // the same within the line limit, over many lines: every token is still found, quickly
    QString manyBash, manyRust;
    for (int k = 0; k < 50; ++k) {
        manyBash += QString("${x}").repeated(490) + "\n";
        manyRust += QString("#[]").repeated(660) + "\n";
    }
    auto [mbMs, mbTokens] = timed(manyBash, "bash");
    auto [mrMs, mrTokens] = timed(manyRust, "rust");
    QVERIFY2(mbMs < 50 && mrMs < 50, qPrintable(QString("%1 / %2 ms").arg(mbMs).arg(mrMs)));
    QCOMPARE(mbTokens.size(), 50); // one merged variable run per line
    QCOMPARE(mrTokens.size(), 50);
}

void SwitchboardTests::highlighterLeavesTextPlain() {
    const QString sample = "\"x\" // y 42 true foo(1) # z";
    for (const QString lang : {"", "text", "txt", "plain", "output", "log"})
        QVERIFY2(Highlight::tokenize(sample, lang).isEmpty(), qPrintable(lang));
    // a console transcript: the prompt and command, never the output
    auto console = kindsOf("$ make\nerror: \"x\" 42 // not code", "console");
    QCOMPARE(console["$"], QString("prompt"));
    QCOMPARE(console["make"], QString("function"));
    QCOMPARE(console.size(), 2);
    // unknown languages: a quote needs its closing one on the same line
    auto prose = kindsOf("it's done\nfoo(\"ok\") and 'also'", "zig");
    QVERIFY(!prose.contains("'s done"));
    QCOMPARE(prose["\"ok\""], QString("string"));
    QCOMPARE(prose["'also'"], QString("string"));
    QCOMPARE(prose["foo"], QString("function"));
}

void SwitchboardTests::codeLabelsAreExplicit() {
    QCOMPARE(Highlight::label(""), QString("text"));
    QCOMPARE(Highlight::label("cpp"), QString("c++"));
    QCOMPARE(Highlight::label("go"), QString("go"));
    // names that are special to a JS object lookup are just names
    for (const QString name : {"constructor", "__proto__", "toString", "hasOwnProperty", "valueOf"})
        QCOMPARE(Highlight::label(Highlight::languageId(name)), name.toLower());
    Theme theme(QDir::tempPath() + "/sb-no-theme");
    Markdown md(&theme);
    const auto rows = md.segments("```constructor\nx\n```\n\n```__proto__\ny\n```\n\n```\nz\n```", 14);
    QCOMPARE(rows[0].toMap()["label"].toString(), QString("constructor"));
    QCOMPARE(rows[1].toMap()["label"].toString(), QString("__proto__"));
    QCOMPARE(rows[2].toMap()["label"].toString(), QString("text"));
}

void SwitchboardTests::openSegmentsAreNotCached() {
    Theme theme(QDir::tempPath() + "/sb-no-theme");
    Markdown md(&theme);
    QString code;
    for (int k = 0; k < 5000; ++k)
        code += QString("line_%1 := compute(%1) // step\n").arg(k);
    // a streaming block, highlighted on every update, is not kept
    md.highlight(code, "go", 20, false);
    md.highlight(code + "more", "go", 20, false);
    QCOMPARE(md.cachedChars(), 0);
    // a finished one is, and only what it renders is held: 20 lines, not 5000
    const QString folded = md.highlight(code, "go", 20);
    QVERIFY(md.cachedChars() > 0);
    QVERIFY2(md.cachedChars() < code.size() + 20 * 600,
             qPrintable(QString::number(md.cachedChars()) + " for " + QString::number(folded.size())));
    QCOMPARE(folded.capacity(), folded.size());
    // the same for the documents the transcript is filled with
    const qsizetype html = md.cachedChars();
    md.codeDocument(code, "go", 20, false);
    QCOMPARE(md.cachedChars(), html);
    md.codeDocument(code, "go", 20);
    QVERIFY(md.cachedChars() > html);
    QVERIFY2(md.cachedChars() - html < 20 * 600, qPrintable(QString::number(md.cachedChars() - html)));
    // while an answer streams, its last (unfinished) prose segment is not kept
    auto show = [&](const QString &text, bool streaming) { // (what RichMessage does)
        for (const QVariant &v : md.segments(text, 14, streaming))
            if (const QVariantMap m = v.toMap(); m["kind"] == "md")
                md.proseDocument(m["md"].toString(), 14, m["keep"].toBool());
            else
                md.codeDocument(m["code"].toString(), m["lang"].toString(), 0, !(streaming && !m["closed"].toBool()));
    };
    const qsizetype before = md.cachedChars();
    show("Intro\n\n```go\nx\n```\n\nThe tail is being wri", true);
    const qsizetype withIntro = md.cachedChars();
    QVERIFY(withIntro > before); // "Intro" is finished
    show("Intro\n\n```go\nx\n```\n\nThe tail is being written", true);
    QCOMPARE(md.cachedChars(), withIntro);
    // once it's done, it is
    show("Intro\n\n```go\nx\n```\n\nThe tail is being written.", false);
    QVERIFY(md.cachedChars() > withIntro);
}

void SwitchboardTests::fencesInNestedListsAreLifted() {
    QCOMPARE(segmentSummary(Markdown::split("1. Step\n   - sub:\n     ```sh\n     make\n       -j4\n     ```\n   - next")),
             QString("md:1. Step\n   - sub: | code[bash]:make\n  -j4 | md:   - next"));
    // an item whose content starts at column 4
    QCOMPARE(segmentSummary(Markdown::split("-   Step\n\n    ```go\n    x\n    ```")), QString("md:-   Step\n | code[go]:x"));
    // deeper than the item's content + 3 is not a fence
    QCOMPARE(Markdown::split("- a\n\n        ```\n        x\n        ```").size(), 1);
    // outside lists, four spaces is still indented code
    QCOMPARE(segmentSummary(Markdown::split("x\n\n    ```\n    y")), QString("md:x\n | code[]:```\ny"));
}

void SwitchboardTests::structureCharactersStayOnTheirLine() {
    Theme theme(QDir::tempPath() + "/sb-no-theme");
    Markdown md(&theme);
    const QString code = QString("a") + QChar(0xFDD1) + "b" + QChar(0xFDD0) + "c" + QChar(0x2029) + "d" + QChar(0x2028)
                       + "e" + QChar(0xFFFC) + "f\x0b" "g\x0c" "h";
    for (const QString lang : {"", "go", "html"}) {
        QTextDocument doc;
        doc.setHtml(md.highlight(code, lang));
        QCOMPARE(doc.blockCount(), 1);
        QCOMPARE(doc.rootFrame()->childFrames().size(), 0);
    }
}

// Tokens come out in order and never overlap, whatever the input.
void SwitchboardTests::tokensNeverOverlap() {
    const QString alphabet = "\"'`#=[]{}:;\n \t$/*-+.,<>&|\\x1_a()!@%~";
    QRandomGenerator rng(7);
    const QStringList langs{"bash", "console", "go", "js", "ts", "json", "python", "yaml", "toml", "dockerfile",
                            "sql", "c", "cpp", "qml", "markdown", "diff", "ini", "html", "rust", "java",
                            "kotlin", "zig", ""};
    // and the pieces that start and end constructs
    const QStringList pieces{"\"\"\"", "'''", "[[", "]]", " = ", "key", "\n", "# c", "${", "}", "- ", ": ", "| ",
                             "&a ", "*b ", "!t ", "/*", "*/", "//", "<!--", "-->", "<a ", "/>", "\\\n", "```",
                             "@@ ", "+", "$ ", "r#\"", "\"#", "'a", "f\"", "export ", "[x]\n", "\t"};
    for (int round = 0; round < 1500; ++round) {
        QString code;
        const int n = 1 + rng.bounded(120);
        for (int k = 0; k < n; ++k)
            code += rng.bounded(2) ? QString(alphabet[rng.bounded(alphabet.size())]) : pieces[rng.bounded(pieces.size())];
        for (const QString &lang : langs) {
            int last = 0;
            for (const auto &t : Highlight::tokenize(code, lang)) {
                QVERIFY2(t.start >= last && t.length > 0 && t.start + t.length <= code.size(),
                         qPrintable(lang + ": " + QString::number(t.start) + "/" + QString::number(t.length)
                                    + " after " + QString::number(last) + " in " + code.toUtf8().toPercentEncoding()));
                last = t.start + t.length;
            }
        }
    }
}

void SwitchboardTests::clipboardCopiesExactly() {
    Clipboard clipboard;
    clipboard.copy("echo \"hi\"\n\tdone");
    QCOMPARE(QGuiApplication::clipboard()->text(), QString("echo \"hi\"\n\tdone"));
}

// A code block's long lines wrap inside it, at any width, instead of scrolling sideways: at
// a word's end when they can, anywhere in a word longer than the line (a URL, base64). The
// code's own line breaks and indentation stay; a selection and Copy give the code exactly.
// A wheel over a block scrolls the chat. Wrapped, a block still folds at 20 lines as they
// show; one streaming in only grows; a 20,000-character line and a 500-line block stay quick.
void SwitchboardTests::codeBlocksWrapInsteadOfScrolling() {
    Theme theme(qEnvironmentVariable("SB_SHOT_THEME")); // (a folder with theme/colors.toml: another theme)
    Markdown md(&theme);
    Clipboard clipboard;
    const QString token = QString("aGVsbG8gd29ybGQ").repeated(20); // 300 characters, no break
    const QString code = "func main() {\n    // " + QString("a comment long enough to wrap onto the next line ").repeated(3).trimmed()
                         + "\n    url := \"https://example.invalid/" + token + "\"\n\tshort()\n}";
    // (an answer's block is the code as written: its spaces and tabs)
    const QList<Markdown::Segment> segs = Markdown::split("Here:\n\n```go\n" + code + "\n```\n");
    QCOMPARE(segs.size(), 2);
    QCOMPARE(segs[1].text, code);
    for (const int width : {480, 900}) {
        QmlHarness h(width + 40, 900);
        h.view.rootContext()->setContextProperty("theme", &theme);
        h.view.rootContext()->setContextProperty("markdown", &md);
        h.view.rootContext()->setContextProperty("clipboard", &clipboard);
        QVERIFY2(h.load("import QtQuick\nFlickable { id: f; contentHeight: 3000; WheelHandler { acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad; onWheel: (e) => f.contentY = Math.max(0, f.contentY - e.angleDelta.y) } CodeBlock { objectName: \"block\"; x: 20; width: " + QByteArray::number(width)
                        + "; height: implicitHeight; lang: \"go\"; label: \"go\"; stateKey: \"wrap/" + QByteArray::number(width) + "\" } }"),
                 qPrintable(h.warnings.join("\n")));
        auto *block = qobject_cast<QQuickItem *>(h.find("block"));
        QVERIFY(block);
        block->setProperty("code", code);
        block->setProperty("lines", 5);
        QTest::qWait(50);
        QQuickItem *edit = nullptr, *copy = nullptr;
        for (QQuickItem *i : block->findChildren<QQuickItem *>()) {
            QVERIFY2(!i->inherits("QQuickFlickable"), "a code block doesn't scroll");
            QVERIFY(i->property("icon").toString() != "text-wrap"); // (no wrap toggle: it always wraps)
            if (i->inherits("QQuickTextEdit"))
                edit = i;
            if (i->property("labelled").toBool())
                copy = i;
        }
        QVERIFY(edit && copy);
        // the text is as wide as the block, and no line is wider than the text
        QVERIFY(edit->width() <= block->width());
        const qreal room = edit->width() - edit->property("leftPadding").toReal() - edit->property("rightPadding").toReal();
        QVERIFY2(edit->property("contentWidth").toReal() <= room + 0.5,
                 qPrintable(QString("%1 > %2").arg(edit->property("contentWidth").toReal()).arg(room)));
        QTextDocument *doc = edit->property("textDocument").value<QQuickTextDocument *>()->textDocument();
        QCOMPARE(doc->blockCount(), 5); // the code's own lines
        const QTextBlock comment = doc->findBlockByNumber(1), url = doc->findBlockByNumber(2);
        QVERIFY(comment.text().startsWith("    // a comment"));
        QVERIFY(url.text().startsWith("    url := "));
        QCOMPARE(doc->findBlockByNumber(3).text(), QString("\tshort()"));
        // the comment wraps between words; the URL's long word breaks where the line ends
        QVERIFY(comment.layout()->lineCount() >= 2);
        for (int l = 1; l < comment.layout()->lineCount(); ++l)
            QCOMPARE(comment.text().at(comment.layout()->lineAt(l).textStart() - 1), QChar(' '));
        QVERIFY(url.layout()->lineCount() >= 2);
        for (int l = 0; l < url.layout()->lineCount(); ++l)
            QVERIFY(url.layout()->lineAt(l).naturalTextWidth() <= room + 0.5);
        QVERIFY(edit->property("lineCount").toInt() > 5);
        h.shot(QString("code-block-wrapped-%1").arg(width));
        QVERIFY(!block->property("tall").toBool());
        // a selection is the code, without the wrapping's breaks
        QMetaObject::invokeMethod(edit, "selectAll");
        QCOMPARE(edit->property("selectedText").toString().replace(QChar(0x2029), '\n'), code);
        // Copy: the code, exactly
        QGuiApplication::clipboard()->clear();
        h.click(copy);
        QTRY_COMPARE(QGuiApplication::clipboard()->text(), code);
        // a wheel over the block is the chat's (its handler, as ChatPane's)
        auto *chat = qobject_cast<QQuickItem *>(h.view.rootObject());
        const QPointF at = block->mapToScene(QPointF(block->width() / 2, block->height() / 2));
        QWheelEvent down(at, h.view.mapToGlobal(at), QPoint(), QPoint(0, -120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(&h.view, &down);
        QTRY_VERIFY(chat->property("contentY").toReal() > 0);
        QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
    }

    QmlHarness h(520, 900);
    h.view.rootContext()->setContextProperty("theme", &theme);
    h.view.rootContext()->setContextProperty("markdown", &md);
    h.view.rootContext()->setContextProperty("clipboard", &clipboard);
    QVERIFY(h.load("import QtQuick\nRectangle { width: 520; height: 900; color: Ui.bg; CodeBlock { objectName: \"block\"; x: 20; y: 20; width: 480; height: implicitHeight; lang: \"js\"; label: \"js\" } }"));
    auto *block = qobject_cast<QQuickItem *>(h.find("block"));
    QQuickItem *edit = nullptr, *copy = nullptr;
    for (QQuickItem *i : block->findChildren<QQuickItem *>()) {
        if (i->inherits("QQuickTextEdit"))
            edit = i;
        if (i->property("labelled").toBool())
            copy = i;
    }
    QVERIFY(edit && copy);

    // The fold is 20 lines as they show: 20 that fit stay open; a 21st, the code's own or a
    // wrapped one, folds the block to exactly the first 20's height.
    const auto numbered = [](int n) {
        QStringList l;
        for (int k = 1; k <= n; ++k)
            l << QString("line %1").arg(k);
        return l.join('\n');
    };
    qreal twenty = 0;
    for (const int n : {19, 20, 21}) {
        block->setProperty("code", numbered(n));
        block->setProperty("lines", n);
        QTRY_COMPARE(block->property("tall").toBool(), n > 20);
        QTRY_COMPARE(edit->property("lineCount").toInt(), qMin(n, 20));
        QCOMPARE(h.texts(block).contains("Show all 21 lines"), n > 20);
        if (n == 20)
            twenty = edit->height();
    }
    QCOMPARE(block->property("foldHeight").toReal(), twenty);
    QCOMPARE(block->height(), 34 + twenty + 32);
    block->setProperty("code", numbered(19) + "\n" + QString("x").repeated(400));
    block->setProperty("lines", 20);
    QTRY_VERIFY(block->property("folded").toBool());
    QVERIFY(edit->property("lineCount").toInt() > 21);
    QVERIFY(h.texts(block).contains("Show all"));
    QVERIFY(edit->height() > twenty);
    QVERIFY2(qAbs(block->property("foldHeight").toReal() - twenty) < 0.01, qPrintable(QString::number(block->property("foldHeight").toReal() - twenty)));
    QCOMPARE(block->height(), 34 + block->property("foldHeight").toReal() + 32);
    h.shot("code-block-folded-at-a-wrapped-line");
    // opened, it stays open when its message's items are made again (CodeState)
    block->setProperty("stateKey", "wrap/tall");
    block->setProperty("expanded", true);
    QTRY_COMPARE(block->height(), 34 + edit->height() + 32);
    block->setProperty("stateKey", "");
    block->setProperty("expanded", false);
    block->setProperty("stateKey", "wrap/tall");
    QVERIFY(block->property("expanded").toBool());
    block->setProperty("stateKey", "");
    block->setProperty("expanded", false);

    // one minified line of 20,000 characters: shown up to 2000 (highlighter.cpp), wrapped and
    // folded at 20 lines; quick; Copy still gives all of it
    QString minified;
    for (int k = 0; minified.size() < 20000; ++k)
        minified += QString("var a%1=b(%1);").arg(k);
    minified.truncate(20000);
    QElapsedTimer took;
    took.start();
    block->setProperty("code", minified);
    block->setProperty("lines", 1);
    QTRY_VERIFY(block->property("tall").toBool());
    QVERIFY2(took.elapsed() < 2000, qPrintable(QString::number(took.elapsed())));
    QVERIFY(block->property("folded").toBool());
    const qreal foldHeight = block->property("foldHeight").toReal();
    QVERIFY(edit->height() > foldHeight);
    QVERIFY2(block->height() <= 34 + foldHeight + 32 + 1, qPrintable(QString::number(block->height())));
    QVERIFY(h.texts(block).contains("Show all")); // (one line of code: no count)
    QVERIFY(edit->property("textDocument").value<QQuickTextDocument *>()->textDocument()->toPlainText().endsWith(
        QString("  … %1 more characters").arg(QLocale().toString(18000))));
    QVERIFY(!h.texts(block).contains("Show all 1 lines"));
    h.shot("code-block-one-long-line");
    QGuiApplication::clipboard()->clear();
    h.click(copy);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), minified);
    block->setProperty("expanded", true);
    QTRY_VERIFY(block->height() > edit->height());
    QVERIFY(h.texts(block).contains("Show less"));
    block->setProperty("expanded", false);

    // 500 long lines: 20 laid out folded (as tall as 20 unwrapped lines: 20 rows), all of them
    // once shown, quickly
    QString many;
    for (int l = 0; l < 500; ++l)
        many += QString("const row%1 = await fetchRow(%1, { retries: 3, timeoutMs: 2500, label: \"row-%1\" }); // keep\n").arg(l);
    many.chop(1);
    took.restart();
    block->setProperty("code", many);
    block->setProperty("lines", 500);
    QTRY_VERIFY(h.texts(block).contains("Show all 500 lines"));
    QCOMPARE(edit->property("textDocument").value<QQuickTextDocument *>()->textDocument()->blockCount(), 20);
    QVERIFY(block->height() <= 34 + foldHeight + 32 + 1);
    h.shot("code-block-500-lines");
    block->setProperty("expanded", true);
    QTRY_COMPARE(edit->property("textDocument").value<QQuickTextDocument *>()->textDocument()->blockCount(), 500);
    QVERIFY(edit->property("lineCount").toInt() > 500); // (wrapped)
    QVERIFY2(took.elapsed() < 3000, qPrintable(QString::number(took.elapsed())));
    block->setProperty("expanded", false);

    // streaming in, line by line and within a long line: the block only grows, and past 20
    // lines it folds (no jump when it closes)
    block->setProperty("code", "");
    block->setProperty("lines", 1);
    block->setProperty("live", true);
    block->setProperty("closed", false);
    QTest::qWait(20);
    qreal last = block->height();
    QString streamed;
    for (int step = 0; step < 90; ++step) {
        streamed += step % 7 == 6 ? QString("\n") : QString("chunk %1 of a long streamed line, ").arg(step);
        block->setProperty("code", streamed);
        block->setProperty("lines", int(streamed.count('\n')) + 1);
        QCoreApplication::processEvents();
        QVERIFY2(block->height() >= last, qPrintable(QString("step %1: %2 after %3").arg(step).arg(block->height()).arg(last)));
        last = block->height();
    }
    QVERIFY(block->property("folded").toBool());
    block->setProperty("closed", true);
    block->setProperty("live", false);
    QTest::qWait(20);
    QCOMPARE(block->height(), last);
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

double SwitchboardTests::threadCpuMs() {
    timespec ts{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6;
}

// A made-up chat for the benchmark: 366 events in 60 turns. Each turn has a user message,
// 2–7 tool calls, and a markdown answer with a list, inline code and links; every second
// answer has a 5–30 line Go block, every fifth a table. Always the same.
QVariantList SwitchboardTests::syntheticHistory() {
    QVariantList out;
    int id = 0;
    auto ev = [&](const char *type, const QVariantMap &payload) {
        ++id;
        out << QVariantMap{{"id", id}, {"thread_id", "t1"}, {"type", type}, {"payload", payload}, {"ts", 1700000000 + id}};
    };
    for (int turn = 0; turn < 60; ++turn) {
        ev("user_message", {{"text", QString("Turn %1: please look at the scroll code and tell me what you find.").arg(turn)}});
        const int tools = 2 + (turn * 7) % 5 + (turn % 10 == 0 ? 1 : 0);
        for (int k = 0; k < tools; ++k)
            ev("tool_call", {{"id", QString("c%1_%2").arg(turn).arg(k)}, {"title", QString("grep -n \"pattern%1\" src/file%2.cpp").arg(k).arg(turn)},
                             {"status", "completed"}, {"kind", "bash"}, {"output", QString("src/file%1.cpp:%2: match\n").arg(turn).arg(k).repeated(4)}});
        QString md = QString("## Findings for turn %1\n\nI read **the code** in `src/chatpane%1.qml` and the [Qt docs](https://doc.qt.io/qt-6/qml-qtquick-listview.html). "
                             "The view keeps a `cacheBuffer` of rows and rebuilds the rest; see also [the spec](https://example.invalid/spec/%1).\n\n"
                             "- the first point, with `inline code` and a [link](https://example.invalid/a%1)\n"
                             "- a second point that is long enough to wrap onto another line in a narrow window, so layout has some work to do\n"
                             "  - a nested point with *emphasis*\n"
                             "- the third point\n\n"
                             "1. step one\n2. step two, `make -j4`\n3. step three\n\n").arg(turn);
        if (turn % 2 == 0) {
            const int lines = 5 + (turn * 11) % 26;
            md += "```go\n";
            for (int l = 0; l < lines; ++l)
                md += QString("    if v, err := load(ctx, \"key%1\"); err != nil { return fmt.Errorf(\"load %d: %w\", %1, err) } // line %1\n").arg(l);
            md += "```\n\n";
        }
        if (turn % 5 == 0)
            md += "| Variant | Mean | p90 |\n|---|---:|---:|\n| master | 32.4 ms | 41 ms |\n| fixed | `4.1 ms` | 9 ms |\n\n";
        md += "That is all for this turn; tell me if you want the change.";
        ev("assistant_text", {{"message_id", QString("m%1").arg(turn)}, {"text", md}});
    }
    return out;
}

// Answers with tables, as agents write them: a narrow one after a heading, a wide one with
// long cells, right-aligned numbers, inline code, links and an empty cell, and one in a list.
QString SwitchboardTests::tableAnswer() {
    return "### Settings in this theme\n"
           "| Setting | Value |\n|---|---|\n| Theme | Tokyo Night |\n| Corner radius | `0` |\n| Font | JetBrains Mono |\n\n"
           "Here is how the services did over the last week. The gateway is the only one over budget; "
           "see [the dashboard](https://example.invalid/d) for the raw numbers.\n\n"
           "| Service | Region | Status | p50 (ms) | p99 (ms) | Requests/day | Owner | Notes |\n"
           "|:---|:---:|:---:|---:|---:|---:|---|---|\n"
           "| `api-gateway` | eu-west-1 | degraded | 41.2 | 1,204.9 | 12,480,113 | platform | p99 regressed after the TLS change on Tuesday; rollback is ready in [#4182](https://example.invalid/pr/4182) |\n"
           "| `auth` | eu-west-1 | healthy | 8.7 | 31.0 | 3,104,557 | identity | |\n"
           "| `search-indexer` | us-east-2 | healthy | 112.5 | 380.2 | 98,201 | search | Batch jobs at 02:00 UTC push p99 up; expected |\n"
           "| `billing` | eu-central-1 | healthy | 15.0 | 64.8 | 410,022 | payments | Owner on leave until the 12th |\n\n"
           "Next steps:\n\n"
           "1. Check the support matrix:\n\n"
           "   | OS | Supported | Since |\n   |---|:---:|---:|\n   | Linux | yes | 0.1 |\n   | macOS | partial | 0.4 |\n   | Windows | no | |\n\n"
           "2. Then run `make -j8` and compare.\n";
}

// Scrolled past a table and back to the top, the text above it is drawn again, wherever
// markdown is shown as one text. (Qt draws a TextEdit's `text` of over 10000 characters only
// where it is in view, and on the way back up it stops at a table.)
void SwitchboardTests::markdownComesBackAboveATable_data() {
    QTest::addColumn<QString>("where");
    for (const char *where : {"work", "artifact", "memory"})
        QTest::newRow(where) << where;
}

void SwitchboardTests::markdownComesBackAboveATable() {
    QFETCH(QString, where);
    QString doc = "# Checkout report\n\n";
    auto paragraphs = [&](int n) {
        for (int i = 1; i <= n; ++i)
            doc += QString("Finding %1: the cart is read in one query.\n\n").arg(i);
    };
    auto table = [&](int rows) {
        doc += "| Route | Before | After |\n|---|--:|--:|\n";
        for (int i = 1; i <= rows; ++i)
            doc += QString("| /cart/%1 | %2 ms | %3 ms |\n").arg(i).arg(900 + i).arg(200 + i);
        doc += "\n";
    };
    paragraphs(6);
    table(22);
    paragraphs(8);
    table(3);
    paragraphs(40);

    MainWindowHarness mw;
    QVERIFY(mw.ready);
    QVERIFY(mw.md->render(doc, 13).size() > 10000);
    seedWindow(mw.backend, mw.pid);
    WorkSeed work;
    QJsonObject coupon = work.cards[0].toObject();
    coupon["report"] = doc;
    coupon["asks"] = coupon["pulls"] = coupon["checked_by"] = QJsonArray{};
    work.cards[0] = coupon;
    mw.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method != "GET" || r.path != "/projects/" + mw.pid + "/memory/notes/checkout.md")
            return false;
        out = QJsonDocument(QJsonObject{{"content", doc}}).toJson(QJsonDocument::Compact);
        return true;
    };
    work.serve(mw);
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    QQuickItem *text = nullptr;
    if (where == "work") {
        QTRY_VERIFY((text = named(workTab(w), "workReport")));
    } else if (where == "artifact") {
        mw.backend.m_artifact = QVariantMap{{"id", "ar_0123456789"}, {"title", "Checkout report"}, {"kind", "markdown"}, {"version", 1}, {"latest", 1}, {"content", doc}};
        emit mw.backend.artifactChanged();
        auto *viewer = w->findChild<QObject *>("artifactViewer");
        QVERIFY(viewer);
        QMetaObject::invokeMethod(viewer, "open");
        QTRY_VERIFY(viewer->property("opened").toBool());
        text = named(viewer->property("panel").value<QQuickItem *>(), "artifactReadText");
    } else {
        auto *popup = w->findChild<QObject *>("memoryViewerPopup");
        QVERIFY(popup);
        QMetaObject::invokeMethod(popup, "openFile", Q_ARG(QVariant, "notes/checkout.md"));
        QTRY_VERIFY(popup->property("opened").toBool());
        QTRY_COMPARE(popup->property("content").toString(), doc);
        text = named(popup->property("contentItem").value<QQuickItem *>(), "memoryReadText");
    }
    QVERIFY(text);
    QQuickItem *view = text->parentItem();
    while (view && !view->inherits("QQuickFlickable"))
        view = view->parentItem();
    QVERIFY(view);
    QTRY_VERIFY(view->property("contentHeight").toReal() > 3 * view->height());
    QVERIFY(still(w, view));
    // (the text alone: not the scroll bar, which fades)
    const QRect box = view->mapRectToScene(QRectF(0, 0, view->width() - 24, view->height())).toRect() & QRect(0, 0, w->width(), w->height());
    auto at = [&](qreal y) {
        view->setProperty("contentY", y);
        return w->grabWindow().copy(box);
    };
    const QImage top = at(0);
    mw.shot(w, "above-a-table-" + where);
    const qreal end = std::floor(view->property("contentHeight").toReal() - view->height());
    for (int step : {40, 66, 90, 129}) {
        for (qreal y = 0; y < end; y += step)
            at(y);
        for (qreal y = end; y > 0; y -= step)
            at(y);
        const QImage back = at(0);
        if (back != top)
            mw.shot(w, "above-a-table-" + where + "-back");
        QVERIFY2(back == top, qPrintable(QString("%1: scrolled to the end and back in steps of %2, the top isn't as it was").arg(where).arg(step)));
    }
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// A chat gets a new title: a text that doesn't name it keeps its selection, one that does shows
// the title.
void SwitchboardTests::markdownKeepsItsSelection() {
    QmlHarness h;
    Markdown md(&h.theme);
    h.view.rootContext()->setContextProperty("markdown", &md);
    QVERIFY2(h.load("import QtQuick\nColumn {\n"
                    " MarkdownText { objectName: \"plain\"; width: 400; keep: false; md: \"Some **finished** text\" }\n"
                    " MarkdownText { objectName: \"naming\"; width: 400; md: \"See t07cb27175a\" } }"),
             qPrintable(h.warnings.join("\n")));
    QObject *plain = h.find("plain"), *naming = h.find("naming");
    QMetaObject::invokeMethod(plain, "select", Q_ARG(int, 5), Q_ARG(int, 13));
    QCOMPARE(plain->property("selectedText").toString(), QString("finished"));
    md.setChatTitles({{"t07cb27175a", "Fix chat follow"}});
    QCOMPARE(plain->property("selectedText").toString(), QString("finished"));
    QVERIFY(naming->property("text").toString().contains("Fix chat follow"));
    plain->setProperty("md", "Another text");
    QVERIFY(plain->property("text").toString().contains("Another text"));
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// A long text scrolled down stays there: when it's clicked, when it gets the focus back after
// the keyboard was used, and when an agent saves a new version. (The focus coming back counted as a
// control Tab had come to, and scrolled the text to its top.)
void SwitchboardTests::longTextKeepsItsPlace_data() {
    QTest::addColumn<bool>("artifact");
    QTest::newRow("artifact") << true;
    QTest::newRow("work") << false;
}

void SwitchboardTests::longTextKeepsItsPlace() {
    QFETCH(bool, artifact);
    QString doc = "# Checkout report\n\n";
    for (int i = 1; i <= 120; ++i)
        doc += QString("## Finding %1\n\nThe cart is read in one query.\n\n").arg(i);
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    QJsonObject saved{{"id", "ar_0123456789"}, {"project_id", mw.pid}, {"title", "Checkout report"}, {"kind", "markdown"}, {"version", 1}, {"content", doc}};
    mw.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.path != "/artifacts/ar_0123456789")
            return false;
        out = QJsonDocument(saved).toJson(QJsonDocument::Compact);
        return true;
    };
    WorkSeed work;
    QJsonObject coupon = work.cards[0].toObject();
    coupon["report"] = doc;
    work.cards[0] = coupon;
    if (!artifact)
        work.serve(mw);
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    QQuickItem *text = nullptr;
    if (artifact) {
        auto *viewer = w->findChild<QObject *>("artifactViewer");
        QVERIFY(viewer);
        mw.backend.openArtifact("ar_0123456789", 0, false, true);
        QTRY_VERIFY(viewer->property("opened").toBool() && mw.backend.m_artifact.value("version").toInt() == 1);
        text = named(viewer->property("panel").value<QQuickItem *>(), "artifactReadText");
    } else {
        QTRY_VERIFY((text = named(workTab(w), "workReport")));
    }
    QVERIFY(text);
    QQuickItem *view = text->parentItem();
    while (view && !view->inherits("QQuickFlickable"))
        view = view->parentItem();
    QVERIFY(view);
    QTRY_VERIFY(view->property("contentHeight").toReal() > 3 * view->height());
    QVERIFY(still(w, view));

    const qreal place = view->height() * 2;
    auto settled = [&] { return still(w, view) ? view->property("contentY").toReal() : -1; };
    view->setProperty("contentY", place);
    QTest::mouseClick(w, Qt::LeftButton, {}, view->mapToScene(QPointF(view->width() / 2, view->height() / 2)).toPoint());
    QTRY_COMPARE(w->activeFocusItem(), text);
    QCOMPARE(settled(), place);

    QTest::keyClick(w, Qt::Key_Down);
    QVERIFY(still(w, view));
    view->setProperty("contentY", place);
    QWindow other;
    other.resize(100, 100);
    other.show();
    other.requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(&other));
    QTRY_VERIFY(!w->activeFocusItem());
    w->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(w));
    QTRY_COMPARE(w->activeFocusItem(), text);
    QCOMPARE(settled(), place);

    if (artifact) {
        // (the chat under it takes the focus and the modal takes it back)
        QQuickItem *composer = named(w->contentItem(), "composerInput");
        QVERIFY(composer);
        composer->forceActiveFocus();
        QVERIFY(w->activeFocusItem() != text);
        QTRY_COMPARE(w->activeFocusItem(), text);
        QCOMPARE(settled(), place);

        QTest::keyClick(w, Qt::Key_Tab);
        QVERIFY(w->activeFocusItem() != text);
        text->forceActiveFocus(Qt::BacktabFocusReason); // (back from another control: it fills the view already)
        QCOMPARE(w->activeFocusItem(), text);
        QCOMPARE(settled(), place);
        const qreal end = std::floor(view->property("contentHeight").toReal() - view->height());
        view->setProperty("contentY", end);
        QTest::keyClick(w, Qt::Key_Tab);
        QVERIFY(w->activeFocusItem() != text);
        text->forceActiveFocus(Qt::BacktabFocusReason);
        QCOMPARE(settled(), end);
        view->setProperty("contentY", place);

        saved["version"] = 2;
        saved["content"] = doc + "## Added since\n\nThe agent's last words.\n";
        mw.backend.handleEvent({{"type", "artifact"}, {"project_id", mw.pid}, {"payload", QVariantMap{{"id", "ar_0123456789"}, {"by", "t1"}}}});
        QTRY_VERIFY(text->property("text").toString().contains("last words"));
        QCOMPARE(settled(), place);
    } else {
        // (a dialog used with the keyboard, then closed)
        auto *dialog = w->findChild<QObject *>("projectDlg");
        QVERIFY(dialog);
        QVERIFY(QMetaObject::invokeMethod(dialog, "openFor", Q_ARG(QVariant, true)));
        QTRY_VERIFY(dialog->property("opened").toBool() && w->activeFocusItem() != text);
        QTest::keyClick(w, Qt::Key_Tab);
        QTest::keyClick(w, Qt::Key_Tab);
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QTRY_COMPARE(w->activeFocusItem(), text);
        QCOMPARE(settled(), place);
    }
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// Tables in answers are their own segments (in a list item too, at its depth), sized in
// C++: aligned as their delimiter row says; as wide as their text when they fit; a wide one
// keeps its columns readable and scrolls instead of squashing them; selectable as text.
void SwitchboardTests::markdownTables() {
    Theme theme(QDir::tempPath() + "/sb-no-theme");
    Markdown md(&theme);
    QStringList kinds;
    QVariantList tables;
    for (const QVariant &v : md.segments(tableAnswer(), 14)) {
        const QVariantMap s = v.toMap();
        kinds << s["kind"].toString() + (s["indent"].toInt() ? QString("@%1").arg(s["indent"].toInt()) : QString());
        if (s["kind"] == "table")
            tables << s;
    }
    QCOMPARE(kinds.join(" "), QString("md table md table md table@40 md"));
    QVERIFY(tables[0].toMap()["md"].toString().startsWith("| Setting | Value |\n|---|---|\n"));
    QVERIFY(tables[2].toMap()["md"].toString().startsWith("| OS | Supported | Since |\n|---|:---:|---:|\n| Linux")); // (de-indented)
    // not tables: no delimiter row, a delimiter row with fewer cells, a table in code; a pipe
    // in inline code or escaped stays in its cell
    for (const QString &prose : {QString("a | b\nc | d\n"), QString("| a | b |\n|---|\n| 1 | 2 |\n"), QString("```\n| a | b |\n|---|---|\n```\n")})
        for (const QVariant &v : md.segments(prose, 14))
            QVERIFY2(v.toMap()["kind"] != "table", qPrintable(prose));
    QCOMPARE(md.segments("| `a|b` | c \\| d |\n|---|---|\n| 1 | 2 |\n", 14).value(0).toMap()["kind"].toString(), QString("table"));
    // while streaming, a header whose delimiter row is still arriving isn't shown as text
    const QVariantList streamed = md.segments("Results:\n\n| a | b |\n|:-", 14, true);
    QCOMPARE(streamed.size(), 1);
    QCOMPARE(streamed[0].toMap()["md"].toString(), QString("Results:\n"));
    // ...nor one whose delimiter row hasn't begun
    const QVariantList headerOnly = md.segments("Results:\n\n| a | b |\n", 14, true);
    QCOMPARE(headerOnly.size(), 1);
    QCOMPARE(headerOnly[0].toMap()["md"].toString(), QString("Results:\n"));

    // the documents: no grid, the columns' widths fixed; kept through put() as TableBlock gets them
    auto doc = [&](const QString &table, int width, QTextDocument &d) {
        Markdown::put(&d, md.tableDocument(table, 13, width));
        QTextTable *t = nullptr;
        for (QTextFrame *f : d.rootFrame()->childFrames())
            if ((t = qobject_cast<QTextTable *>(f)))
                break;
        return t;
    };
    auto widths = [](QTextTable *t) {
        QList<qreal> w;
        for (const QTextLength &l : t->format().columnWidthConstraints()) {
            w << l.rawValue();
            if (l.type() != QTextLength::FixedLength)
                return QList<qreal>();
        }
        return w;
    };
    auto sum = [](const QList<qreal> &w) { return std::accumulate(w.begin(), w.end(), qreal(0)); };
    {
        QTextDocument d;
        QTextTable *t = doc(tables[2].toMap()["md"].toString(), 700, d);
        QVERIFY(t);
        QCOMPARE(t->format().border(), 0.0);
        QCOMPARE(t->format().headerRowCount(), 1);
        QCOMPARE(widths(t).size(), 3);
        QVERIFY(sum(widths(t)) < 400); // as wide as its text, not the chat
        // alignment from the delimiter row: left, centre, right
        QVERIFY(!(t->cellAt(1, 0).firstCursorPosition().blockFormat().alignment() & (Qt::AlignHCenter | Qt::AlignRight | Qt::AlignTrailing)));
        QVERIFY(t->cellAt(1, 1).firstCursorPosition().blockFormat().alignment() & Qt::AlignHCenter);
        QVERIFY(t->cellAt(1, 2).firstCursorPosition().blockFormat().alignment() & (Qt::AlignRight | Qt::AlignTrailing));
        QCOMPARE(t->cellAt(0, 1).firstCursorPosition().charFormat().fontWeight(), int(QFont::DemiBold)); // header
        QCOMPARE(t->cellAt(1, 0).format().toTableCellFormat().leftPadding(), qreal(Markdown::tableCellPadX));
    }
    const QString wide = tables[1].toMap()["md"].toString();
    QTextDocument roomy, narrow;
    const QList<qreal> fit = widths(doc(wide, 2000, roomy)), scroll = widths(doc(wide, 400, narrow));
    QCOMPARE(fit.size(), 8);
    QCOMPARE(scroll.size(), 8);
    QVERIFY(sum(fit) < 2000);
    QVERIFY2(sum(scroll) > 400, qPrintable(QString::number(sum(scroll)))); // too wide: it scrolls...
    for (int c = 0; c < 7; ++c) // ...and the short columns keep their width
        QCOMPARE(scroll[c], fit[c]);
    QVERIFY(scroll[7] < fit[7] && scroll[7] <= 22 * 13); // the notes wrap at the cap
    QTextDocument snug;
    const QList<qreal> between = widths(doc(wide, int(sum(fit)) - 120, snug));
    QVERIFY(sum(between) <= sum(fit) - 120); // a little too wide: the notes wrap, nothing scrolls
    QVERIFY(between[7] < fit[7]);

    // In the chat: a TableBlock per table, the wide one scrolling in a narrow pane; its text
    // selects and copies; nothing printed
    QmlHarness h(520, 1400);
    h.view.rootContext()->setContextProperty("markdown", &md);
    QVERIFY2(h.load("import QtQuick\nRichMessage { width: 480; text: " + QJsonDocument(QJsonArray{tableAnswer()}).toJson(QJsonDocument::Compact).mid(1).chopped(1) + " }"),
             qPrintable(h.warnings.join("\n")));
    QTest::qWait(100);
    QList<QQuickItem *> blocks;
    std::function<void(QQuickItem *)> find = [&](QQuickItem *i) {
        for (QQuickItem *c : i->childItems()) {
            if (c->property("tableWidth").isValid())
                blocks << c;
            find(c);
        }
    };
    find(h.view.contentItem());
    QCOMPARE(blocks.size(), 3);
    QVERIFY(!blocks[0]->property("scrolls").toBool());
    QVERIFY(blocks[1]->property("scrolls").toBool());
    QVERIFY(blocks[1]->property("tableWidth").toReal() > blocks[1]->width());
    QCOMPARE(blocks[2]->x(), 40.0); // in the list item
    QCOMPARE(blocks[0]->property("rows").toList().size(), 5); // 4 rows' tops and the bottom
    QVERIFY(blocks[0]->implicitHeight() > 4 * 20);
    QQuickItem *edit = nullptr;
    for (QQuickItem *i : blocks[1]->findChildren<QQuickItem *>())
        if (i->inherits("QQuickTextEdit"))
            edit = i;
    QVERIFY(edit);
    QMetaObject::invokeMethod(edit, "selectAll");
    const QString selected = edit->property("selectedText").toString();
    QVERIFY2(selected.contains("api-gateway") && selected.contains("12,480,113") && selected.contains("Owner on leave"), qPrintable(selected));
    // Shift + wheel scrolls the wide table sideways; a plain wheel is the chat's
    QQuickItem *flick = nullptr;
    for (QQuickItem *i : blocks[1]->findChildren<QQuickItem *>())
        if (i->inherits("QQuickFlickable"))
            flick = i;
    QVERIFY(flick);
    auto wheel = [&](Qt::KeyboardModifiers mods) {
        const QPointF at = flick->mapToScene(QPointF(flick->width() / 2, flick->height() / 2));
        QWheelEvent e(at, h.view.mapToGlobal(at), QPoint(), QPoint(0, -120), Qt::NoButton, mods, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(&h.view, &e);
        QTest::qWait(20);
    };
    wheel(Qt::NoModifier);
    QCOMPARE(flick->property("contentX").toReal(), 0.0);
    wheel(Qt::ShiftModifier);
    QVERIFY2(flick->property("contentX").toReal() > 0, qPrintable(flick->property("contentX").toString()));
    // The row under the pointer lights: exactly that row (one band, on its lines), and it
    // stays lit while the pointer rests there; off the table, nothing is lit.
    for (QQuickItem *t : {blocks[0], blocks[1]}) {
        QQuickItem *band = nullptr;
        for (QQuickItem *i : t->findChildren<QQuickItem *>())
            if (i->objectName() == "tableRowHover")
                band = i;
        QVERIFY(band);
        const QVariantList rows = t->property("rows").toList();
        const qreal top = t->property("tableTop").toReal();
        for (int r = 1; r < rows.size() - 1; ++r) {
            const qreal rowTop = 1 + rows[r].toReal() - top, rowBottom = 1 + rows[r + 1].toReal() - top;
            // near the row's top, its middle and its bottom edge: always this row
            for (const qreal y : {rowTop + 2, (rowTop + rowBottom) / 2, rowBottom - 2}) {
                const QPoint at = t->mapToScene(QPointF(24, y)).toPoint();
                QTest::mouseMove(&h.view, at + QPoint(3, 0));
                QTest::mouseMove(&h.view, at);
                QTest::qWait(30);
                const QString where = QString("row %1 at y %2 (%3..%4)").arg(r).arg(y).arg(rowTop).arg(rowBottom);
                QVERIFY2(band->isVisible(), qPrintable(where));
                QVERIFY2(band->property("row").toInt() == r, qPrintable(where + ": lit " + band->property("row").toString()));
                const QRectF lit = band->mapRectToItem(t, QRectF(0, 0, band->width(), band->height()));
                QVERIFY2(qAbs(lit.top() - rowTop) < 1.01 && qAbs(lit.bottom() - rowBottom) < 1.01,
                         qPrintable(where + QString(": band %1..%2").arg(lit.top()).arg(lit.bottom())));
            }
            QTest::qWait(400); // resting: still lit
            QVERIFY2(band->isVisible() && band->property("row").toInt() == r, qPrintable(QString("row %1 after resting").arg(r)));
        }
        QTest::mouseMove(&h.view, QPoint(h.view.width() - 2, h.view.height() - 2));
        QTest::qWait(30);
        QVERIFY(!band->isVisible());
    }
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));

    // a table streaming in: its rows grow in place, the caret stays in the table
    QmlHarness s(520, 600);
    s.view.rootContext()->setContextProperty("markdown", &md);
    QVERIFY2(s.load("import QtQuick\nRichMessage { width: 480; streaming: true; text: \"Results:\\n\\n| Variant | Mean |\\n|---|---:|\\n| master | 40.5 ms |\\n| fix\" }"),
             qPrintable(s.warnings.join("\n")));
    QTest::qWait(200);
    auto streamedTable = [&]() -> QQuickItem * {
        blocks.clear();
        find(s.view.contentItem());
        return blocks.value(0);
    };
    QQuickItem *live = streamedTable();
    QVERIFY(live);
    QCOMPARE(live->property("rows").toList().size(), 4); // header, master, the half row, bottom
    // the row under the pointer stays lit, the same one, while more of the table streams in
    QQuickItem *liveBand = nullptr;
    for (QQuickItem *i : live->findChildren<QQuickItem *>())
        if (i->objectName() == "tableRowHover")
            liveBand = i;
    QVERIFY(liveBand);
    {
        const QVariantList lr = live->property("rows").toList();
        const QPoint on = live->mapToScene(QPointF(24, 1 + (lr[1].toReal() + lr[2].toReal()) / 2 - live->property("tableTop").toReal())).toPoint();
        QTest::mouseMove(&s.view, on + QPoint(3, 0));
        QTest::mouseMove(&s.view, on);
        QTRY_VERIFY(liveBand->isVisible());
        QCOMPARE(liveBand->property("row").toInt(), 1);
    }
    QSignalSpy bandDropped(liveBand, SIGNAL(visibleChanged()));
    const QRectF litAt = liveBand->mapRectToItem(live, QRectF(0, 0, liveBand->width(), liveBand->height()));
    for (const char *more : {"ed", "ed | 4", "ed | 4.1 ms |", "ed | 4.1 ms |\n| oth", "ed | 4.1 ms |\n| other | 9"}) {
        s.view.rootObject()->setProperty("text", QString("Results:\n\n| Variant | Mean |\n|---|---:|\n| master | 40.5 ms |\n| fix") + more);
        QTest::qWait(160); // (past the streaming throttle)
        QCOMPARE(streamedTable(), live);
        QVERIFY2(liveBand->isVisible() && liveBand->property("row").toInt() == 1, more);
    }
    s.view.rootObject()->setProperty("text", QString("Results:\n\n| Variant | Mean |\n|---|---:|\n| master | 40.5 ms |\n| fixed | 4.1 ms |\n| other | 9 ms |"));
    QTRY_COMPARE(streamedTable() ? streamedTable()->property("rows").toList().size() : 0, 5);
    QCOMPARE(streamedTable(), live); // (the same item, updated)
    QVERIFY(liveBand->isVisible());
    QCOMPARE(liveBand->property("row").toInt(), 1);
    QCOMPARE(bandDropped.count(), 0); // (never unlit on the way)
    QCOMPARE(liveBand->mapRectToItem(live, QRectF(0, 0, liveBand->width(), liveBand->height())).top(), litAt.top());
    QTest::mouseMove(&s.view, QPoint(s.view.width() - 2, s.view.height() - 2));
    const QRectF caret = live->property("caret").toRectF();
    QVERIFY2(caret.y() >= 0 && caret.bottom() <= live->height() + 1 && caret.x() > live->property("tableWidth").toReal() / 2 && caret.x() <= live->property("tableWidth").toReal(),
             qPrintable(QString("%1,%2 %3x%4 in %5x%6").arg(caret.x()).arg(caret.y()).arg(caret.width()).arg(caret.height()).arg(live->width()).arg(live->height())));
    QVERIFY2(s.warnings.isEmpty(), qPrintable(s.warnings.join("\n")));
}

// Pictures (SB_SHOTS) of answers with tables in the chat pane: dark and light, at the chat's
// width and in a narrow pane.
void SwitchboardTests::transcriptTableShots() {
    const QString dir = qEnvironmentVariable("SB_SHOTS");
    if (dir.isEmpty())
        QSKIP("set SB_SHOTS");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel");
    qmlRegisterType<KeyedModel>("Switchboard", 1, 0, "KeyedModel");
    QTemporaryDir themeDir;
    QDir(themeDir.path()).mkpath("theme");
    for (const QString look : {"dark", "light"}) {
        QFile colors(themeDir.path() + "/theme/colors.toml");
        QVERIFY(colors.open(QIODevice::WriteOnly));
        colors.write(paletteToml(look));
        colors.close();
        Theme theme(themeDir.path());
        Markdown md(&theme);
        PreviewSandbox preview;
        Clipboard clipboard;
        Backend backend("http://127.0.0.1:1");
        backend.m_threads.insert("t1", QVariantMap{{"id", "t1"}, {"project_id", "p"}, {"kind", "orchestrator"}, {"status", "idle"}});
        QQuickView view;
        QStringList warnings;
        QObject::connect(view.engine(), &QQmlEngine::warnings, [&](const QList<QQmlError> &ws) {
            for (const auto &w : ws)
                warnings << w.toString();
        });
        view.engine()->addImageProvider("icon", new IconProvider);
        for (auto [name, obj] : std::initializer_list<std::pair<const char *, QObject *>>{
                 {"theme", &theme}, {"backend", &backend}, {"swbctl", Swbctl::shared()}, {"markdown", &md}, {"preview", &preview}, {"clipboard", &clipboard}})
            view.rootContext()->setContextProperty(name, obj);
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.setSource(QUrl("qrc:/ChatPane.qml"));
        QCOMPARE(view.status(), QQuickView::Ready);
        view.resize(1000, 1500);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        backend.m_chat.setTidy(true);
        backend.m_chat.load({QVariantMap{{"id", 1}, {"thread_id", "t1"}, {"type", "user_message"}, {"payload", QVariantMap{{"text", "How did the services do this week?"}}}, {"ts", 1700000001}},
                             QVariantMap{{"id", 2}, {"thread_id", "t1"}, {"type", "assistant_text"}, {"payload", QVariantMap{{"message_id", "m1"}, {"text", tableAnswer()}}}, {"ts", 1700000002}},
                             // a card shows its markdown as one text: the table in it is drawn in the text
                             QVariantMap{{"id", 3}, {"thread_id", "t1"}, {"type", "agent_message"}, {"ts", 1700000003},
                                         {"payload", QVariantMap{{"kind", "task"}, {"from", "coordinator"}, {"to", "fixer"},
                                                                 {"text", "Roll back the gateway:\n\n| Step | Owner | ETA (min) |\n|---|---|---:|\n| Revert `tls.go` | fixer | 10 |\n| Redeploy | platform | 25 |\n\nThen report back."}}}}});
        backend.m_threadId = "t1";
        emit backend.threadSelected();
        QTest::qWait(500);
        QDir().mkpath(dir);
        const QString name = "tables-" + look;
        QVERIFY(view.grabWindow().save(dir + "/" + name + ".png"));
        if (look == "dark") {
            view.resize(560, 1700);
            QTest::qWait(500);
            QVERIFY(view.grabWindow().save(dir + "/" + name + "-narrow.png"));
        }
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join("\n")));
    }
}

// Pictures (SB_SHOTS) of an answer's rich text in the chat pane, dark then light: a heading,
// links and a chat-title link, inline code, nested and numbered lists, a table, code blocks
// (short, folded, expanded, a diff) and a streaming answer with its caret.
void SwitchboardTests::transcriptRichTextShots() {
    const QString dir = qEnvironmentVariable("SB_SHOTS");
    if (dir.isEmpty())
        QSKIP("set SB_SHOTS");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel");
    qmlRegisterType<KeyedModel>("Switchboard", 1, 0, "KeyedModel");
    QTemporaryDir themeDir;
    QDir(themeDir.path()).mkpath("theme");
    auto look = [&](const QString &name) {
        QFile colors(themeDir.path() + "/theme/colors.toml");
        QVERIFY(colors.open(QIODevice::WriteOnly));
        colors.write(paletteToml(name));
    };
    look("dark");
    Theme theme(themeDir.path());
    Markdown md(&theme);
    md.setChatTitles({{"t07cb27175a", "Fix chat follow"}});
    PreviewSandbox preview;
    Clipboard clipboard;
    Backend backend("http://127.0.0.1:1");
    backend.m_threads.insert("t1", QVariantMap{{"id", "t1"}, {"project_id", "p"}, {"kind", "orchestrator"}, {"status", "running"}});
    QQuickView view;
    view.engine()->addImageProvider("icon", new IconProvider);
    for (auto [name, obj] : std::initializer_list<std::pair<const char *, QObject *>>{
             {"theme", &theme}, {"backend", &backend}, {"swbctl", Swbctl::shared()}, {"markdown", &md}, {"preview", &preview}, {"clipboard", &clipboard}})
        view.rootContext()->setContextProperty(name, obj);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl("qrc:/ChatPane.qml"));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.resize(1000, 2300);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    QString go;
    for (int l = 0; l < 26; ++l)
        go += QString("    total += weigh(items[%1], \"key-%1\") // line %1\n").arg(l);
    const QString answer =
        "## Scrolling, measured\n\n"
        "The rows are rebuilt in `RichMessage.qml`; see [the ListView docs](https://doc.qt.io/qt-6/qml-qtquick-listview.html) "
        "and the work in t07cb27175a, or `t07cb27175a` alone. **Bold** and *italic* stay as they were.\n\n"
        "- first point, with `inline code` and a [link](https://example.invalid/a)\n"
        "- a second point that is long enough to wrap onto another line, so the hanging indent shows how the list lays out its text\n"
        "  - a nested point with *emphasis*\n"
        "- third point\n\n"
        "1. build: `make -j4`\n2. run the tests\n3. compare\n\n"
        "| Variant | Mean | p90 |\n|---|---:|---:|\n| master | 40.5 ms | 50 ms |\n| fixed | `4.1 ms` | 9 ms |\n\n"
        "```bash\nqmake6 switchboard.pro && make -j4   # build\n./switchboard_tests chatPaneBenchmark\n```\n\n"
        "```go\n" + go + "```\n\n"
        "```go\n" + go + "```\n\n"
        "```diff\n--- a/RichMessage.qml\n+++ b/RichMessage.qml\n@@ -74,4 +74,4 @@\n-    text: seg.html\n+    // filled from C++\n     textFormat: TextEdit.RichText\n```\n\n"
        "That is all.";
    backend.m_chat.setTidy(true);
    backend.m_chat.load({QVariantMap{{"id", 1}, {"thread_id", "t1"}, {"type", "user_message"}, {"payload", QVariantMap{{"text", "Why is scrolling slow?"}}}, {"ts", 1700000001}},
                         QVariantMap{{"id", 2}, {"thread_id", "t1"}, {"type", "assistant_text"}, {"payload", QVariantMap{{"message_id", "m1"}, {"text", answer}}}, {"ts", 1700000002}}});
    backend.m_threadId = "t1";
    emit backend.threadSelected();
    backend.handleEvent({{"id", 0}, {"thread_id", "t1"}, {"type", "assistant_delta"},
                         {"payload", QVariantMap{{"message_id", "m2"}, {"text", "Streaming now: a `fix` with [a link](https://example.invalid/b) and\n\n```go\nfunc main() {\n    fmt.Println(\"hi\")"}}}});
    QTest::qWait(400);
    // the second long block expanded, the first left folded
    QList<QQuickItem *> tall;
    std::function<void(QQuickItem *)> find = [&](QQuickItem *i) {
        for (QQuickItem *c : i->childItems()) {
            if (c->property("fold").isValid() && c->property("tall").toBool())
                tall << c;
            find(c);
        }
    };
    find(view.contentItem());
    QCOMPARE(tall.size(), 2);
    tall[1]->setProperty("expanded", true);
    QTest::qWait(300);
    QDir().mkpath(dir);
    QVERIFY(view.grabWindow().save(dir + "/transcript-rich-dark.png"));
    QSignalSpy changed(&md, &Markdown::changed);
    look("light");
    QVERIFY(changed.wait(3000));
    QTest::qWait(400);
    QVERIFY(view.grabWindow().save(dir + "/transcript-rich-light.png"));
}

// A heading whose styled first part ends up formatted as the next is (they merge as it's
// set): the styling doesn't walk on into freed fragments. From a coordinator's real chat,
// which crashed the details view (an agent's message renders at 11 px there).
void SwitchboardTests::markdownStylesMergingFragments() {
    Theme theme(QDir::tempPath() + "/sb-no-theme");
    Markdown md(&theme);
    for (int px : {11, 12, 13, 15}) {
        QTextDocument doc;
        doc.setHtml(md.render("#### 1. **Exact Tools/Dependencies**\n\nafter", px));
        QCOMPARE(doc.toPlainText(), QString("1. Exact Tools/Dependencies\nafter"));
    }
}

// The documents the transcript is filled with (fill, fillCode) look as the HTML did: the
// same text, block spacing, lists, tables, links and colours.
void SwitchboardTests::filledDocumentsMatchTheHtml() {
    Theme theme(QDir::tempPath() + "/sb-no-theme");
    Markdown md(&theme);
    md.setChatTitles({{"t07cb27175a", "Fix chat follow"}});
    auto describe = [](const QTextDocument &doc) { // every block's and fragment's formats
        QStringList out;
        for (QTextBlock b = doc.begin(); b.isValid(); b = b.next()) {
            QString line;
            QDebug(&line) << b.text() << b.blockFormat().properties() << b.charFormat().properties()
                          << (b.textList() ? b.textList()->format().properties() : QMap<int, QVariant>())
                          << bool(QTextCursor(b).currentTable());
            for (auto it = b.begin(); !it.atEnd(); ++it)
                QDebug(&line) << it.fragment().text() << it.fragment().charFormat().properties();
            out << line;
        }
        return out;
    };
    const QString text = "## Heading\n\nSee [docs](https://example.invalid/d), t07cb27175a and `code` **bold** *it*.\n\n"
                         "- one\n- two with `x`\n  - nested\n\n1. first\n2. second\n\n| A | B |\n|---|---:|\n| 1 | `2` |\n\nend";
    // (and texts that start with a list, a table, a heading; a document filled again)
    for (const QString &md0 : {text, QString("- a\n- b `c`\n\nx"), QString("| a | b |\n|---|---|\n| 1 | 2 |"), QString("# Top\n\n> quoted")}) {
        QTextDocument fromHtml, filled;
        fromHtml.setHtml(md.render(md0, 15));
        Markdown::put(&filled, md.proseDocument(text, 15));
        Markdown::put(&filled, md.proseDocument(md0, 15));
        const QStringList want = describe(fromHtml), got = describe(filled);
        for (int i = 0; i < qMax(want.size(), got.size()); ++i)
            if (want.value(i) != got.value(i))
                qWarning("block %d\n want %s\n got  %s", i, qPrintable(want.value(i)), qPrintable(got.value(i)));
        QCOMPARE(got.join("\n"), want.join("\n"));
    }
    QString go;
    for (int l = 0; l < 30; ++l)
        go += QString("    x := f(\"s%1\") // c\n").arg(l);
    for (const auto &[code, lang] : {std::pair<QString, QString>{go, "go"}, {"--- a\n+++ b\n@@ -1 +1 @@\n-old\n+new\n same\n\n\tz\r\n", "diff"}}) {
        for (int lines : {0, 20}) {
            QTextDocument h, d;
            h.setHtml(md.highlight(code, lang, lines));
            Markdown::put(&d, md.codeDocument(code, lang, lines));
            const QStringList want = describe(h), got = describe(d);
            for (int i = 0; i < qMax(want.size(), got.size()); ++i)
                if (want.value(i) != got.value(i))
                    qWarning("%s block %d\n want %s\n got  %s", qPrintable(lang), i, qPrintable(want.value(i)), qPrintable(got.value(i)));
            QCOMPARE(got.join("\n"), want.join("\n"));
        }
    }
}
