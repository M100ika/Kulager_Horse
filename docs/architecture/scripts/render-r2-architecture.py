"""Build both Russian R2 reports from Markdown. Requires reportlab and PT Sans.

Run: python3 docs/architecture/scripts/render-r2-architecture.py
The short report has five explicit editorial pages. The full report flows naturally.
"""
from pathlib import Path
import csv
import re
from xml.sax.saxutils import escape

from reportlab.lib import colors
from reportlab.lib.pagesizes import A4
from reportlab.lib.styles import ParagraphStyle
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.platypus import (
    BaseDocTemplate, Flowable, Frame, PageBreak, PageTemplate, Paragraph,
    Spacer, Table, TableStyle,
)

ROOT = Path(__file__).resolve().parents[1]
FONTS = Path('/usr/share/fonts/truetype/paratype')
for face, filename in [('Text', 'PTS55F.ttf'), ('Bold', 'PTS75F.ttf'),
                       ('Italic', 'PTS56F.ttf')]:
    pdfmetrics.registerFont(TTFont(face, str(FONTS / filename)))
pdfmetrics.registerFontFamily('Text', normal='Text', bold='Bold',
                            italic='Italic', boldItalic='Bold')
pdfmetrics.registerFont(TTFont('Symbols',
    '/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf'))

W, H = A4
M = 43
WIDTH = W - 2 * M
INK = colors.HexColor('#24333B')
MUTED = colors.HexColor('#60737A')
ACCENT = colors.HexColor('#22655F')
LINE = colors.HexColor('#D5DFDF')
PALE = colors.HexColor('#F0F5F4')
WARM = colors.HexColor('#F8F1E6')

STYLES = {
    'body': ParagraphStyle('body', fontName='Text', fontSize=10.5,
                           leading=14.2, textColor=INK, spaceAfter=8),
    'title': ParagraphStyle('title', fontName='Bold', fontSize=28,
                            leading=32, textColor=INK, spaceAfter=10),
    'section': ParagraphStyle('section', fontName='Bold', fontSize=20,
                              leading=25, textColor=INK, spaceAfter=13,
                              keepWithNext=True),
    'sub': ParagraphStyle('sub', fontName='Bold', fontSize=12.5,
                          leading=16, textColor=ACCENT, spaceBefore=9,
                          spaceAfter=7, keepWithNext=True),
    'cell': ParagraphStyle('cell', fontName='Text', fontSize=9.4,
                           leading=12.1, textColor=INK),
    'head': ParagraphStyle('head', fontName='Bold', fontSize=9.3,
                           leading=12, textColor=ACCENT),
    'small': ParagraphStyle('small', fontName='Text', fontSize=8.4,
                            leading=11, textColor=MUTED),
}


def inline(text):
    text = escape(text)
    def link(match):
        label, url = match.groups()
        if not url.startswith('http'):
            return label
        return f'<link href="{url}" color="#22655F">{label}</link>'
    text = re.sub(r'\[([^\]]+)\]\(([^)]+)\)', link, text)
    text = re.sub(r'\*\*(.*?)\*\*', r'<b>\1</b>', text)
    text = text.replace('`', '')
    for symbol in ('→', '≥', 'η', '≈'):
        text = text.replace(symbol, f'<font name="Symbols">{symbol}</font>')
    return text


class Architecture(Flowable):
    """Logical CAN topology; power and high-speed paths are described in text."""
    def __init__(self):
        super().__init__()
        self.width = WIDTH
        self.height = 260

    def draw(self):
        c = self.canv
        def label(txt, x, y, font='Text', size=9, color=INK):
            c.setFillColor(color)
            c.setFont(font, size)
            c.drawString(x, y, txt)

        def card(x, y, width, ident, name, detail, warm=False):
            c.setFillColor(WARM if warm else PALE)
            c.setStrokeColor(LINE)
            c.roundRect(x, y, width, 62, 6, fill=1, stroke=1)
            label(ident, x+10, y+44, 'Bold', 10, ACCENT)
            label(name, x+10, y+28, 'Bold', 10.2)
            label(detail, x+10, y+12, size=8.6, color=MUTED)

        label('БОРТОВАЯ СИСТЕМА / 7 СОБСТВЕННЫХ ПЛАТ', 0, 246,
              'Bold', 8.5, MUTED)
        topw = (WIDTH - 22) / 3
        for i, data in enumerate([
            ('P2 CORE', 'Мозг системы', 'MCU + вычислитель'),
            ('P3 LINK', 'Дальняя связь', 'LTE + спутник'),
            ('P4 SENSE', 'Сбор данных', 'GNSS + сила + IMU'),
        ]):
            x = i * (topw+11)
            card(x, 172, topw, *data)
            c.setStrokeColor(ACCENT)
            c.line(x+topw/2, 172, x+topw/2, 145)
        c.setStrokeColor(ACCENT)
        c.setLineWidth(2)
        c.line(12, 145, WIDTH-12, 145)
        c.setLineWidth(.7)
        bottomw = (WIDTH-27)/4
        for i, data in enumerate([
            ('P1 POWER', 'Питание', '5 / 12 / 30 В'),
            ('P6 SAFE', 'Защита', 'Разрешение / сброс'),
            ('P7 CUE', 'Сигнализация', 'Звук / касание'),
            ('P8 DRIVE', 'Приводы', 'CAN: 2 × AK80-64'),
        ]):
            x = i * (bottomw+9)
            c.setStrokeColor(ACCENT)
            c.line(x+bottomw/2, 116, x+bottomw/2, 145)
            card(x, 54, bottomw, *data, warm=(i==1))
        c.setFillColor(colors.white)
        c.rect(8, 124, 285, 13, fill=1, stroke=0)
        label('CAN-SYS · 500 кбит/с · команды и телеметрия', 12, 127,
              'Bold', 8.8, ACCENT)
        c.setFillColor(PALE)
        c.roundRect(0, 7, WIDTH, 32, 5, fill=1, stroke=0)
        label('P5 CHARGE', 10, 20, 'Bold', 10, ACCENT)
        label('На базе: заряд батареи; CAN только при обслуживании',
              104, 20, size=9.4)


class Report(BaseDocTemplate):
    def __init__(self, path, short):
        self.short = short
        self.parts = 'packaging-and-parts' in str(path)
        super().__init__(str(path), pagesize=A4, leftMargin=M,
                         rightMargin=M, topMargin=57, bottomMargin=44,
                         title=('Kulager R2 — габариты и комплектация' if self.parts else
                                'Kulager R2 — архитектура плат' if short else
                                'Kulager R2 — полное описание системы'),
                         author='Kulager', subject='Собственные платы, CAN и план разработки')
        frame = Frame(M, 44, WIDTH, H-101, leftPadding=0, rightPadding=0,
                      topPadding=0, bottomPadding=0, id='body')
        self.addPageTemplates(PageTemplate(id='report', frames=[frame],
                                          onPage=self.furniture))

    def furniture(self, c, doc):
        c.saveState()
        c.setFont('Bold', 9)
        c.setFillColor(ACCENT)
        c.drawString(M, H-31, 'KULAGER / R2')
        c.setFont('Text', 8.4)
        c.setFillColor(MUTED)
        c.drawRightString(W-M, H-31, 'ГАБАРИТЫ И КОМПЛЕКТАЦИЯ' if self.parts
                          else 'АРХИТЕКТУРА СОБСТВЕННЫХ ПЛАТ')
        c.setStrokeColor(LINE)
        c.setLineWidth(.6)
        c.line(M, H-39, W-M, H-39)
        c.line(M, 34, W-M, 34)
        c.drawString(M, 21, '10.12.2026  /  Редакция 2  /  Проектное предложение')
        c.drawRightString(W-M, 21, f'{doc.page} / 5' if self.short else str(doc.page))
        c.restoreState()


def table(lines):
    rows = []
    for line in lines:
        cells = [x.strip() for x in line.strip().strip('|').split('|')]
        if all(re.fullmatch(r':?-+:?', x) for x in cells):
            continue
        rows.append(cells)
    n = len(rows[0])
    ratios = {2: [.36, .64], 3: [.23, .36, .41],
              4: [.19, .23, .33, .25]}.get(n, [1/n]*n)
    if rows[0][0] == 'Код':
        ratios = [.10, .26, .49, .15]
    elif rows[0][0] == 'ID':
        ratios = [.08, .25, .12, .55]
    elif rows[0][0] == 'Плата' and n == 4:
        ratios = [.17, .24, .14, .45]
    data = [[Paragraph(inline(cell), STYLES['head' if i==0 else 'cell'])
             for cell in row] for i, row in enumerate(rows)]
    t = Table(data, colWidths=[WIDTH*r for r in ratios], repeatRows=1,
              hAlign='LEFT')
    t.setStyle(TableStyle([
        ('VALIGN', (0,0), (-1,-1), 'TOP'),
        ('BACKGROUND', (0,0), (-1,0), PALE),
        ('LINEBELOW', (0,0), (-1,0), .7, ACCENT),
        ('LINEBELOW', (0,1), (-1,-1), .35, LINE),
        ('LEFTPADDING', (0,0), (-1,-1), 7),
        ('RIGHTPADDING', (0,0), (-1,-1), 7),
        ('TOPPADDING', (0,0), (-1,-1), 6),
        ('BOTTOMPADDING', (0,0), (-1,-1), 6),
    ]))
    return [t, Spacer(1, 9)]


def parse(source, short):
    lines = source.splitlines()
    story = []
    i = 0
    while i < len(lines):
        line = lines[i].strip()
        i += 1
        if not line:
            continue
        if line == '<!-- pagebreak -->':
            if short:
                story.append(PageBreak())
        elif line == '<!-- architecture -->':
            story.extend([Architecture(), Spacer(1, 7)])
        elif line.startswith('<!--'):
            continue
        elif line.startswith('|'):
            group = [line]
            while i < len(lines) and lines[i].strip().startswith('|'):
                group.append(lines[i].strip())
                i += 1
            story.extend(table(group))
        elif line.startswith('# '):
            if not short:
                story.append(Paragraph(inline(line[2:]), STYLES['title']))
        elif line.startswith('## '):
            if not short and not line.startswith('## 1.'):
                story.append(PageBreak())
            story.append(Paragraph(inline(line[3:]), STYLES['section']))
        elif line.startswith('### '):
            story.append(Paragraph(inline(line[4:]), STYLES['sub']))
        elif line.startswith('- '):
            story.append(Paragraph('• '+inline(line[2:]), STYLES['body']))
        elif re.match(r'^\d+\. ', line):
            story.append(Paragraph(inline(line), STYLES['body']))
        else:
            group = [line]
            while (i < len(lines) and lines[i].strip() and
                   not lines[i].startswith(('#', '|', '<!--', '- '))):
                group.append(lines[i].strip())
                i += 1
            story.append(Paragraph(inline(' '.join(group)), STYLES['body']))
    return story


def update_parts_tables():
    """Refresh only marked Markdown tables from the planning CSV registers."""
    directory = ROOT.parents[1] / 'electrical' / 'bom'
    def read(name):
        with (directory / name).open(newline='') as f:
            return list(csv.DictReader(f))
    boards = read('iteration-r2-boards.csv')
    parts = read('iteration-r2-common-components.csv')
    peripherals = read('iteration-r2-peripherals.csv')
    def mdtable(header, rows):
        return '\n'.join('| ' + ' | '.join(str(c).replace('|', '/') for c in row) + ' |'
                         for row in [header, ['---']*len(header), *rows])
    def expand(match):
        key = match.group(1)
        if key == 'board-sizes':
            header = ['Плата', 'Контур L × W, мм', 'H, мм', 'Слои / диапазон контура, мм']
            rows = [[r['id']+' '+r['code'], r['pcb_length_mm']+' × '+r['pcb_width_mm'],
                     r['assembled_height_budget_mm'], r['layers_proposed']+' / '+r['outline_range_mm']]
                    for r in boards]
        elif key.startswith('common-parts:'):
            header = ['Код', 'Номинал / корпус', 'Параметры / назначение', 'На 4 / склад']
            rows = [[r['id'], r['value']+' / '+r['package'],
                     r['rating']+'. '+r['purpose'],
                     r['qty_four_estimate']+' / '+r['stock_four_plus_30pct']]
                    for r in parts if r['category'] == key.split(':')[1]]
        else:
            header = ['ID', 'Периферия', 'На 4', 'Подключение / примечание']
            rows = []
            for r in peripherals:
                if r['group'] != key.split(':')[1]:
                    continue
                qty = (r['qty_four_min'] if r['qty_four_min'] == r['qty_four_max'] else
                       r['qty_four_min']+'–'+r['qty_four_max'])
                if int(r['shared_base_extra']):
                    qty += '; +'+r['shared_base_extra']+' база'
                rows.append([r['id'], r['item'], qty,
                             r['connected_to']+'. '+r['requirements']+'. '+r['condition']])
        return '<!-- '+key+' -->\n\n'+mdtable(header, rows)+'\n\n<!-- /'+key+' -->'
    path = ROOT / 'iteration-r2-packaging-and-parts.md'
    pattern = r'<!-- (board-sizes|common-parts:\w+|peripherals:\w+) -->(?:[\s\S]*?<!-- /\1 -->)?'
    path.write_text(re.sub(pattern, expand, path.read_text()))


def main():
    update_parts_tables()
    original = {key: (style.fontSize, style.leading)
                for key, style in STYLES.items()}
    for basename, short in [('iteration-r2-board-architecture', True),
                             ('iteration-r2-system-design', False),
                             ('iteration-r2-packaging-and-parts', False)]:
        for key, (size, leading) in original.items():
            STYLES[key].fontSize = size
            STYLES[key].leading = leading
        if short:
            for key, size, leading in [('body', 11.6, 16.5), ('cell', 10.2, 13.5),
                                        ('head', 10.1, 13.3), ('sub', 14, 18)]:
                STYLES[key].fontSize = size
                STYLES[key].leading = leading
        source = ROOT / (basename + '.md')
        output = ROOT / (basename + '.pdf')
        report = Report(output, short)
        report.build(parse(source.read_text(), short))
        if short and report.page != 5:
            raise RuntimeError(f'Short report must have 5 pages; got {report.page}')
        print(f'{output.name}: {report.page} pages')


if __name__ == '__main__':
    main()
