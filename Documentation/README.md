# Inlay documentation website

Open `index.html` directly in a browser or publish this folder to any static host. The website requires no server or external assets. JavaScript enables the topic search. All guides and navigation also work without JavaScript.

The runtime pages come from `CDevelopment/api.md` and `LuaDevelopment/api.md`. Update those guides when the APIs change. From the repository root, regenerate the HTML with Python 3.10 or later.

```powershell
python -m pip install Markdown==3.11.4
python Documentation/generate.py
```

Commit the regenerated HTML alongside edits to the API guides. The generator resolves repository file links to GitHub so the published site can be hosted by itself.
