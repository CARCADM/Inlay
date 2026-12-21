const query = document.querySelector("#query");
if (query) {
    const matches = document.querySelector("#matches");
    const status = document.querySelector("#search-status");
    const list = matches.querySelector("ul");
    const sectionHeadings = new Set(["H2", "H3", "H4"]);
    const topics = [...document.querySelectorAll(".prose h2, .prose h3, .prose h4")].map(heading => {
        const title = heading.textContent;
        let content = title;
        for (let node = heading.nextElementSibling; node && !sectionHeadings.has(node.tagName); node = node.nextElementSibling) {
            content += " " + node.textContent;
        }
        return { id: heading.id, title, content: content.toLowerCase() };
    });

    query.addEventListener("input", () => {
        const terms = query.value.trim().toLowerCase().split(/\s+/).filter(Boolean);
        matches.hidden = terms.length === 0;
        list.replaceChildren();
        if (!terms.length) return;
        const hits = topics.filter(topic => terms.every(term => topic.content.includes(term)));
        hits.sort((a, b) => {
            const score = topic => terms.filter(term => topic.title.toLowerCase().includes(term)).length;
            return score(b) - score(a);
        });
        status.textContent = hits.length ? `${hits.length} matching ${hits.length === 1 ? "topic" : "topics"}` : "No matching topics";
        for (const hit of hits) {
            const item = document.createElement("li");
            const link = document.createElement("a");
            link.href = "#" + hit.id;
            link.textContent = hit.title;
            item.append(link);
            list.append(item);
        }
    });
    query.closest(".reference-search").hidden = false;
}
