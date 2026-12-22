from pathlib import Path
from html import escape
from urllib.parse import quote
import re

root = Path(__file__).resolve().parent
repository = root.parent
origin = "https://github.com/CARCADM/Inlay"
release = origin + "/releases"

def page(title, description, current, content, layout=""):
    links = [("index.html", "Overview"), ("lua.html", "Lua"), ("cpp.html", "C++")]
    navigation = "".join(
        f'<a href="{path}"' + (' aria-current="page"' if path == current else '') +
        f'>{label}</a>' for path, label in links
    )
    return f'''<!doctype html>
<html lang="en">
<head>
    <meta charset="utf-8">
    <meta name="viewport" content="width=device-width, initial-scale=1">
    <meta name="description" content="{escape(description, quote=True)}">
    <meta name="theme-color" content="#401D63">
    <title>{title} · Inlay Documentation</title>
    <link rel="stylesheet" href="style.css">
    <script src="reference.js" defer></script>
</head>
<body>
    <a class="skip" href="#main">Skip to content</a>
    <header class="masthead">
        <div class="bar">
            <a class="brand" href="index.html"><span class="mark" aria-hidden="true"></span>Inlay <span>Docs</span></a>
            <nav aria-label="Main navigation">{navigation}</nav>
            <a class="source" href="{origin}">GitHub <span aria-hidden="true">↗</span></a>
        </div>
    </header>
    <main id="main" class="{layout}">{content}</main>
    <footer><span>Inlay Documentation</span><a href="{release}">Releases ↗</a><a href="{origin}">Source ↗</a></footer>
</body>
</html>
'''

def landing():
    return page("Overview", "Get started with the Inlay Lua and C++ development kits.", "index.html", f'''
    <section class="hero">
        <div>
            <h1>Inlay documentation</h1>
            <p>Build 2D and 3D games with Inlay. Set up a development kit, run your first scene, and look up the rendering, input, and physics APIs.</p>
            <div class="actions"><a class="button primary" href="lua.html#getting-started">Get started with Lua <span aria-hidden="true">→</span></a>
            <a class="button" href="cpp.html#getting-started">Get started with C++ <span aria-hidden="true">→</span></a></div>
        </div>
        <div class="emblem" aria-hidden="true"><span class="mark"></span></div>
    </section>
    <section class="section" aria-labelledby="runtime-title">
        <h2 id="runtime-title">Development runtimes</h2>
        <div class="cards">
            <article class="card">
                <span class="language">Lua 5.4</span>
                <h3>Lua development kit</h3>
                <p>Author scenes in Inlay’s primary scripting language. The launcher manages the window and game loop, and the packager builds a distributable game.</p>
                <a href="lua.html#getting-started">Setup and first scene <span aria-hidden="true">→</span></a>
                <a href="lua.html#api-reference">Lua API reference <span aria-hidden="true">→</span></a>
            </article>
            <article class="card">
                <span class="language">C++17</span>
                <h3>C++ development kit</h3>
                <p>Link the native SDK and control the application loop. Create windows, manage resources, and render through the same engine used by Lua.</p>
                <a href="cpp.html#getting-started">Setup and first scene <span aria-hidden="true">→</span></a>
                <a href="cpp.html#api-reference">C++ API reference <span aria-hidden="true">→</span></a>
            </article>
        </div>
    </section>
    <section class="requirements">
        <h2>Download a kit</h2>
        <p>Both kits target Windows x64 with an OpenGL 4.3 core driver.</p>
        <a href="{release}">Browse release downloads <span aria-hidden="true">↗</span></a>
    </section>''', "overview")

def runtime(kit, language, path, boundary, before):
    from markdown import Markdown

    source = (repository / kit / "api.md").read_text(encoding="utf-8")
    source = re.sub(r"^# .+\n\n", "", source, count=1)
    source = source.replace("## Start a workspace\n\n", "", 1)
    if before:
        source = source.replace(before, "", 1)
    start, reference = source.split(boundary, maxsplit=1)
    def source_link(match):
        target = match[1]
        if target.startswith(("#", "https://", "http://")):
            return match[0]
        kind = "tree" if target.endswith("/") else "blob"
        return f"]({origin}/{kind}/HEAD/{kit}/{quote(target)})"
    if language == "C++":
        reference = "### Entities and components\n" + reference
    document = f"## Getting started\n\n{start}\n## API reference\n\n{reference}"
    document = re.sub(r"\]\(([^)\s]+)\)", source_link, document)
    parser = Markdown(extensions=["fenced_code", "tables", "toc"])
    body = parser.convert(document)
    body = body.replace("<table>", '<div class="table-scroll"><table>').replace("</table>", "</table></div>")
    description = (
        "Set up the Lua launcher, write your first scene, and explore the scripting API."
        if language == "Lua" else
        "Build a native scene with the Inlay SDK and explore the C++ API."
    )
    content = f'''
    <aside class="sidebar">
        <nav aria-label="{language} page contents">
            <a class="back" href="index.html">← Overview</a>
            {parser.toc}
        </nav>
    </aside>
    <article class="reference">
        <header class="doc-header">
            <span class="language">{language} development kit</span>
            <h1>{language} documentation</h1>
            <p>{description}</p>
            <a class="button" href="{release}">Get the {language} kit ↗</a>
        </header>
        <div class="reference-search" hidden>
            <label for="query">Find an API topic</label>
            <input type="search" id="query" placeholder="Try shadows or setOcclusionCulling" autocomplete="off" aria-controls="matches">
            <div id="matches" hidden><p id="search-status" role="status"></p><ul></ul></div>
        </div>
        <div class="prose">{body}</div>
    </article>'''
    return page(f"{language} runtime", description, path, content, "doc-layout")

def main():
    pages = {
        "index.html": landing(),
        "lua.html": runtime("LuaDevelopment", "Lua", "lua.html", "## Lua API\n", ""),
        "cpp.html": runtime("CDevelopment", "C++", "cpp.html", "### Entities and components\n", "## C++ API\n\n"),
    }
    for name, content in pages.items():
        (root / name).write_text(content, encoding="utf-8", newline="\n")

if __name__ == "__main__":
    main()
