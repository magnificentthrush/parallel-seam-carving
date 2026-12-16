// Builds report/report.docx from report/report.md, with a title page in the
// GIKI assignment style. Usage (from the project folder): node report/build_docx.js
// Needs the "docx" npm package. Handles only the Markdown that report.md uses:
// headings, paragraphs, bullet and numbered lists, tables, code blocks, images,
// **bold**, *italic* and `code`.
const fs = require("fs");
const path = require("path");
const {
    AlignmentType, BorderStyle, Document, Footer, HeadingLevel, ImageRun, LevelFormat,
    Packer, PageNumber, TableLayoutType, Paragraph, ShadingType, Table, TableCell, TableRow,
    TextRun, VerticalAlign, WidthType,
} = require("docx");

const DIR = __dirname;
const BODY_FONT = "Calibri";
const TITLE_FONT = "Century Gothic";
const CODE_FONT = "Consolas";
const PAGE_W = 11906, PAGE_H = 16838, MARGIN = 1440; // A4, 1 inch margins
const TEXT_W = PAGE_W - 2 * MARGIN;                   // 9026 DXA
const MAX_IMG_PX = 600;                                // about 6.25 inches

// ---------- image size, so pictures keep their shape ----------
function imageSize(file) {
    const b = fs.readFileSync(file);
    if (b[0] === 0x89) return { w: b.readUInt32BE(16), h: b.readUInt32BE(20), type: "png", data: b };
    let i = 2; // JPEG: look for a start-of-frame marker
    while (i < b.length) {
        const marker = b[i + 1], len = b.readUInt16BE(i + 2);
        if (marker >= 0xc0 && marker <= 0xcf && ![0xc4, 0xc8, 0xcc].includes(marker))
            return { h: b.readUInt16BE(i + 5), w: b.readUInt16BE(i + 7), type: "jpg", data: b };
        i += 2 + len;
    }
    throw new Error("unknown image size: " + file);
}

function picture(file, maxPx = MAX_IMG_PX) {
    const img = imageSize(path.join(DIR, file));
    const scale = Math.min(1, maxPx / img.w);
    return new ImageRun({
        type: img.type, data: img.data,
        transformation: { width: Math.round(img.w * scale), height: Math.round(img.h * scale) },
        altText: { title: file, description: file, name: file },
    });
}

// ---------- inline formatting ----------
function runs(text, base = {}) {
    const out = [];
    for (const part of text.split(/(\*\*[^*]+\*\*|`[^`]+`|\*[^*\s][^*]*\*)/)) {
        if (!part) continue;
        if (part.startsWith("**")) out.push(...runs(part.slice(2, -2), { ...base, bold: true }));
        else if (part.startsWith("`")) out.push(new TextRun({ ...base, text: part.slice(1, -1), font: CODE_FONT, size: 19 }));
        else if (part.startsWith("*") && part.length > 2) out.push(new TextRun({ ...base, text: part.slice(1, -1), italics: true }));
        else out.push(new TextRun({ ...base, text: part }));
    }
    return out;
}

// ---------- tables ----------
function splitRow(line) {
    return line.trim().replace(/^\|/, "").replace(/\|$/, "").split("|").map(s => s.trim());
}

function table(lines) {
    const rows = lines.filter(l => !/^\|[\s|:-]+\|$/.test(l.trim())).map(splitRow);
    const cols = rows[0].length;
    // Column widths by text length, with a floor so short columns stay readable.
    const len = Array(cols).fill(0);
    for (const r of rows) r.forEach((c, i) => { len[i] = Math.max(len[i], Math.min(c.length, 60)); });
    const weight = len.map(l => Math.max(l, 8));
    const sum = weight.reduce((a, b) => a + b, 0);
    const widths = weight.map(w => Math.floor(TEXT_W * w / sum));
    widths[cols - 1] += TEXT_W - widths.reduce((a, b) => a + b, 0);
    const border = { style: BorderStyle.SINGLE, size: 4, color: "A6A6A6" };
    const borders = { top: border, bottom: border, left: border, right: border };
    const small = rows.length <= 10; // keep small tables on one page
    return new Table({
        layout: TableLayoutType.FIXED,
        width: { size: TEXT_W, type: WidthType.DXA },
        columnWidths: widths,
        rows: rows.map((r, ri) => new TableRow({
            tableHeader: ri === 0,
            cantSplit: true,
            children: r.map((c, ci) => new TableCell({
                borders,
                width: { size: widths[ci], type: WidthType.DXA },
                verticalAlign: VerticalAlign.CENTER,
                shading: ri === 0 ? { fill: "1F3864", type: ShadingType.CLEAR, color: "auto" } : undefined,
                margins: { top: 60, bottom: 60, left: 100, right: 100 },
                children: [new Paragraph({
                    spacing: { before: 0, after: 0 },
                    keepNext: small && ri < rows.length - 1,
                    children: runs(c, ri === 0 ? { bold: true, color: "FFFFFF", size: 20 } : { size: 20 }),
                })],
            })),
        })),
    });
}

// ---------- body from Markdown ----------
const numbering = [{
    reference: "bullets",
    levels: [{ level: 0, format: LevelFormat.BULLET, text: "•", alignment: AlignmentType.LEFT,
        style: { paragraph: { indent: { left: 720, hanging: 360 } } } }],
}];
let numberedLists = 0;

function body(md) {
    const lines = md.replace(/\r/g, "").split("\n");
    const out = [];
    let i = 0;
    // The title and the course line go on the title page instead.
    while (i < lines.length && !lines[i].startsWith("## ")) i++;

    const isStart = l => /^(#{1,6} |```|\||!\[|- |\d+\. )/.test(l) || l.trim() === "";
    while (i < lines.length) {
        const line = lines[i];
        if (line.trim() === "") { i++; continue; }

        let m;
        if ((m = /^(#{2,4}) (.*)$/.exec(line))) {
            const level = [HeadingLevel.HEADING_1, HeadingLevel.HEADING_2, HeadingLevel.HEADING_3][m[1].length - 2];
            out.push(new Paragraph({ heading: level, children: runs(m[2]) }));
            i++;
        } else if (line.startsWith("```")) {
            const code = [];
            for (i++; i < lines.length && !lines[i].startsWith("```"); i++) code.push(lines[i]);
            i++;
            code.forEach((c, k) => out.push(new Paragraph({
                shading: { fill: "F2F2F2", type: ShadingType.CLEAR, color: "auto" },
                spacing: { before: k === 0 ? 120 : 0, after: k === code.length - 1 ? 160 : 0, line: 240 },
                indent: { left: 200, right: 200 },
                children: [new TextRun({ text: c || " ", font: CODE_FONT, size: 17 })],
            })));
        } else if (line.startsWith("|")) {
            const rows = [];
            while (i < lines.length && lines[i].startsWith("|")) rows.push(lines[i++]);
            out.push(table(rows));
            out.push(new Paragraph({ spacing: { before: 0, after: 120 }, children: [] }));
        } else if ((m = /^!\[(.*?)\]\((.*?)\)/.exec(line))) {
            out.push(new Paragraph({ alignment: AlignmentType.CENTER, spacing: { before: 120, after: 60 },
                children: [picture(m[2])] }));
            i++;
        } else if (/^- /.test(line) || /^\d+\. /.test(line)) {
            const numbered = /^\d+\. /.test(line);
            let reference = "bullets";
            if (numbered) {
                reference = "numbers" + ++numberedLists;
                numbering.push({ reference, levels: [{ level: 0, format: LevelFormat.DECIMAL, text: "%1.",
                    alignment: AlignmentType.LEFT, style: { paragraph: { indent: { left: 720, hanging: 360 } } } }] });
            }
            while (i < lines.length && (numbered ? /^\d+\. / : /^- /).test(lines[i])) {
                let text = lines[i].replace(/^(- |\d+\. )/, "");
                for (i++; i < lines.length && /^\s+\S/.test(lines[i]); i++) text += " " + lines[i].trim();
                out.push(new Paragraph({ numbering: { reference, level: 0 }, spacing: { after: 80 }, children: runs(text) }));
            }
        } else {
            let text = line.trim();
            for (i++; i < lines.length && !isStart(lines[i]); i++) text += " " + lines[i].trim();
            const caption = /^\*[^*].*\*$/.test(text);
            out.push(new Paragraph({
                alignment: caption ? AlignmentType.CENTER : AlignmentType.JUSTIFIED,
                spacing: { after: caption ? 200 : 140 },
                children: caption ? runs(text.slice(1, -1), { italics: true, size: 19, color: "404040" }) : runs(text),
            }));
        }
    }
    return out;
}

// ---------- title page, as in the GIKI assignment template ----------
function centered(text, opts = {}, spacing = {}) {
    return new Paragraph({ alignment: AlignmentType.CENTER, spacing: { before: 0, after: 0, ...spacing },
        children: [new TextRun({ font: TITLE_FONT, text, ...opts })] });
}

const titlePage = [
    centered("PROJECT REPORT", { size: 56 }, { before: 1200, after: 120 }),
    centered("Parallel Seam Carving with Pthreads", { size: 28, color: "404040" }, { after: 480 }),
    centered("By:", { size: 20 }, { after: 360 }),
    centered("YAWAR KAMAL (2023763)", { bold: true, size: 26 }, { after: 80 }),
    centered("MUAZ NADEEM (2023322)", { bold: true, size: 26 }, { after: 600 }),
    new Paragraph({ alignment: AlignmentType.CENTER, spacing: { after: 600 }, children: [picture("giki_logo.png", 220)] }),
    centered("Submitted to:", { bold: true, size: 26 }, { after: 40 }),
    centered("Sir Waheed Ahmed", { size: 26 }),
    centered("(Course Instructor)", { size: 26 }, { after: 280 }),
    centered("Course:", { bold: true, size: 26 }, { after: 40 }),
    centered("CS-417 Parallel Processing", { size: 26 }, { after: 1500 }),
    new Paragraph({
        alignment: AlignmentType.CENTER,
        border: { top: { style: BorderStyle.SINGLE, size: 8, color: "000000", space: 6 } },
        spacing: { after: 0 },
        children: [new TextRun({ font: "Arial Narrow", bold: true, size: 30, text: "GHULAM ISHAQ KHAN INSTITUTE" })],
    }),
    centered("OF ENGINEERING SCIENCES AND", { font: "Arial Narrow", bold: true, size: 30 }),
    centered("TECHNOLOGY SWABI, TOPI", { font: "Arial Narrow", bold: true, size: 30 }),
];

const pageSetup = { size: { width: PAGE_W, height: PAGE_H }, margin: { top: MARGIN, right: MARGIN, bottom: MARGIN, left: MARGIN } };
const bodyParagraphs = body(fs.readFileSync(path.join(DIR, "report.md"), "utf8"));

const doc = new Document({
    creator: "Yawar Kamal, Muaz Nadeem",
    title: "Parallel Seam Carving with Pthreads",
    styles: {
        default: { document: { run: { font: BODY_FONT, size: 22 }, paragraph: { spacing: { line: 264 } } } },
        paragraphStyles: [
            { id: "Heading1", name: "Heading 1", basedOn: "Normal", next: "Normal", quickFormat: true,
              run: { font: BODY_FONT, size: 32, bold: true, color: "1F3864" },
              paragraph: { spacing: { before: 360, after: 160 }, keepNext: true, outlineLevel: 0,
                  border: { bottom: { style: BorderStyle.SINGLE, size: 6, color: "1F3864", space: 4 } } } },
            { id: "Heading2", name: "Heading 2", basedOn: "Normal", next: "Normal", quickFormat: true,
              run: { font: BODY_FONT, size: 26, bold: true, color: "2E5496" },
              paragraph: { spacing: { before: 240, after: 120 }, keepNext: true, outlineLevel: 1 } },
            { id: "Heading3", name: "Heading 3", basedOn: "Normal", next: "Normal", quickFormat: true,
              run: { font: BODY_FONT, size: 23, bold: true, color: "2E5496" },
              paragraph: { spacing: { before: 200, after: 100 }, keepNext: true, outlineLevel: 2 } },
        ],
    },
    numbering: { config: numbering },
    sections: [
        { properties: { page: pageSetup }, children: titlePage },
        {
            properties: { page: { ...pageSetup, pageNumbers: { start: 1 } } },
            footers: { default: new Footer({ children: [new Paragraph({ alignment: AlignmentType.CENTER,
                children: [new TextRun({ size: 18, color: "595959", children: ["CS-417 Parallel Processing  |  Page ", PageNumber.CURRENT] })] })] }) },
            children: bodyParagraphs,
        },
    ],
});

Packer.toBuffer(doc).then(buf => {
    fs.writeFileSync(path.join(DIR, "report.docx"), buf);
    console.log("wrote report/report.docx");
});
