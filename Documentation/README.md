# Inlay documentation website

Open `index.html` directly in a browser or publish this folder to any static host. The website requires no server or external assets. JavaScript enables the topic search. All guides and navigation also work without JavaScript.

The runtime pages come from [cpp.md](cpp.md) and [lua.md](lua.md). Update those guides when the APIs change. From the repository root, regenerate the HTML with Python 3.10 or later.

```powershell
python -m pip install Markdown==3.11.4
python Documentation/generate.py
```

Commit the regenerated HTML alongside edits to the API guides. Copy updated guides into the matching versioned Hub kits when preparing a release.
