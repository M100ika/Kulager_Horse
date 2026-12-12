"""Build the price-free RU/Chinese market shopping workbook from CSV.

Run from repository root. Requires openpyxl. CSV contains no price data.
"""
from pathlib import Path
from datetime import datetime
import csv
import math
import unicodedata

from openpyxl import Workbook, load_workbook
from openpyxl.styles import Font, PatternFill, Alignment, Border, Side
from openpyxl.worksheet.table import Table, TableStyleInfo
from openpyxl.worksheet.datavalidation import DataValidation
from openpyxl.formatting.rule import FormulaRule
from openpyxl.worksheet.pagebreak import Break
from openpyxl.utils import get_column_letter

ROOT = Path(__file__).resolve().parents[1]
INK, GREEN, LIGHT, YELLOW = '24333B', '22655F', 'EFF5F4', 'FFF0CC'
FONT = 'Microsoft YaHei'


def setup(ws, widths, landscape=True):
    ws.sheet_view.showGridLines = False
    ws.sheet_view.zoomScale = 85
    for i, width in enumerate(widths, 1):
        ws.column_dimensions[get_column_letter(i)].width = width
    ws.sheet_properties.pageSetUpPr.fitToPage = True
    ws.page_setup.orientation = 'landscape' if landscape else 'portrait'
    ws.page_setup.paperSize = ws.PAPERSIZE_A3 if landscape else ws.PAPERSIZE_A4
    ws.page_setup.fitToWidth = 1
    ws.page_setup.fitToHeight = 0
    ws.page_margins.left = ws.page_margins.right = .25
    ws.page_margins.top = ws.page_margins.bottom = .35
    ws.oddHeader.center.text = 'KULAGER / CHINA PROCUREMENT'
    ws.oddFooter.left.text = '12.12.2026'
    ws.oddFooter.right.text = '&P / &N'


def banner(ws, title, subtitle, last_col):
    for row, text, color, size in [(1, title, GREEN, 20), (2, subtitle, LIGHT, 11)]:
        ws.merge_cells(start_row=row, start_column=1, end_row=row, end_column=last_col)
        cell = ws.cell(row, 1, text)
        cell.fill = PatternFill('solid', fgColor=color)
        cell.font = Font(name=FONT, size=size, bold=row == 1,
                         color='FFFFFF' if row == 1 else INK)
        cell.alignment = Alignment(wrap_text=True, vertical='center')
        ws.row_dimensions[row].height = 40 if row == 1 else 34


def cells(ws, row, values, fill=None):
    for col, value in enumerate(values, 1):
        c = ws.cell(row, col, value)
        c.font = Font(name=FONT, size=11, color=INK)
        c.alignment = Alignment(wrap_text=True, vertical='top')
        c.border = Border(bottom=Side(style='hair', color='D5DFDF'))
        if fill:
            c.fill = PatternFill('solid', fgColor=fill)


def heading(ws, row, labels):
    cells(ws, row, labels, GREEN)
    for cell in ws[row]:
        cell.font = Font(name=FONT, size=11, bold=True, color='FFFFFF')
        cell.alignment = Alignment(wrap_text=True, vertical='center')
    ws.row_dimensions[row].height = 32


def text_units(text):
    return sum(2 if unicodedata.east_asian_width(ch) in 'WF' else 1 for ch in str(text))


def row_height(values, widths, minimum=48):
    lines = max(sum(max(1, math.ceil(text_units(line) / max(1, w-2)))
                    for line in str(v or '').split('\n'))
                for v, w in zip(values, widths))
    return max(minimum, lines*16+12)


def main():
    with (ROOT/'china-purchase-300k.csv').open(encoding='utf-8-sig', newline='') as f:
        rows = list(csv.DictReader(f))
    assert len({r['id'] for r in rows}) == len(rows)
    wb = Workbook()
    guide = wb.active
    guide.title = 'Как закупать'
    buy = wb.create_sheet('采购清单')
    notes = wb.create_sheet('Пояснения RU')
    refs = wb.create_sheet('Источники')
    wb.properties.creator = 'Kulager'
    wb.properties.title = 'Kulager — закупка компонентов в Китае'
    wb.properties.subject = 'Китайские наименования и количества; без цен'
    wb.properties.created = datetime(2026, 12, 12)
    wb.properties.modified = datetime(2026, 12, 12)

    setup(guide, [24, 83], landscape=False)
    banner(guide, 'Закупка в Китае / Kulager',
           f'{len(rows)} позиций • запас пассивных компонентов и электроника для прототипов', 2)
    instructions = [
        ('План закупки', 'Ориентир около 300 000 ₸ за товары. Цены, расчётные ставки и скрытые ценовые листы отсутствуют. Фактический итог зависит от предложений продавцов; доставка, поездка и импортные расходы отдельно.'),
        ('Что показывать продавцу', 'Лист 采购清单: полное китайское название, маркировка, количество и требования. Приоритет 1 — обязательное; 2 — общие компоненты; 3 — комплекты для прототипов. Все три группы входят в план корзины.'),
        ('Обязательные позиции', 'C01: 100 нФ / 1206 — 1000 шт. C02: 1 мкФ / 1206 — 500 шт. C03: 10 мкФ / 1206 — 500 шт. R17: 0,005 Ом / R005 / 2512 / 2 Вт / 1% — 100 шт. Не заменять их другими номиналами или корпусами.'),
        ('Если общий итог выше бюджета', 'Сохранить приоритет 1. Сначала уменьшить M04 (камеры) с 4 до 2 и M03 (GNSS) с 4 до 2. Затем отложить M05 (LTE), если нужно. Не заменять оригинальные микросхемы неизвестными аналогами ради суммы.'),
        ('Если остались средства', 'Увеличивать запас C01–C03, R07/R09/R10/R12 или U03 только в пределах остатка. Не докупать случайные силовые модули и не менять список дорогих деталей без согласования.'),
        ('Единицы', '只 — штука компонента; 块 — плата; 套 — полный комплект; 对 — пара; 条 — кабель. Количество означает детали, не катушки. Для каждой строки отдельный пакет/отрезок ленты с ID и параметрами.'),
        ('Проверка перед оплатой', 'Сфотографировать заводские этикетки, полную маркировку и корпус. На микросхемы нужны новые оригинальные детали. Проверить комплектность модулей и работу камеры/GNSS/компьютера у продавца. Записать контакт продавца и условия обмена.'),
        ('Заполнение на рынке', 'В 采购清单 заполнить 已购数量 (куплено) и 商家/备注 (продавец/заметки). Плановое количество не менять: так будет видно, что ещё осталось купить. Лист Пояснения RU поясняет назначение каждого ID.'),
        ('Границы этой закупки', 'Это запас для макетов, не полный BOM четырёх седельных устройств. Двигатели AK80, спутниковые терминалы, батареи и расчётная силовая часть сюда не входят. CM4 покупается один для запуска стенда.'),
        ('Фраза продавцу', '请按清单配货。每种规格单独包装并标注编号、型号、参数和数量。芯片必须全新原装，不要拆机、翻新或打磨重印件。没有指定型号时，请先说明，不要自行替换。'),
    ]
    heading(guide, 4, ['Пункт', 'Инструкция'])
    for i, pair in enumerate(instructions, 5):
        cells(guide, i, pair, LIGHT if i%2 else None)
        guide.row_dimensions[i].height = row_height(pair, [24,83], 52)
    guide.freeze_panes = 'B5'
    guide.print_area = f'A1:B{4+len(instructions)}'

    widths = [7, 10, 54, 34, 9, 6, 58, 10, 20]
    setup(buy, widths)
    banner(buy, 'KULAGER · 中国采购清单',
           '仅列采购规格和数量；不含价格。1 必买 / 2 常用 / 3 样机。数量单位不是整卷。', 9)
    buy.merge_cells('A3:I3')
    buy['A3'] = '重点：1206电容100nF / 1uF / 10uF；采样电阻0.005Ω = 5mΩ = R005（不是R050）。'
    buy['A3'].font = Font(name=FONT, size=12, bold=True, color='9A5600')
    buy.row_dimensions[3].height = 24
    labels = ['编号','顺序','中文采购名称','完整型号 / 规格','数量','单位','验收 / 替代要求','已购数量','商家 / 备注']
    heading(buy, 5, labels)
    for i, r in enumerate(rows, 6):
        vals = [r['id'], r['priority'], r['name_zh'], r['model']+'\n'+r['spec'],
                int(r['quantity']), r['unit_zh'], r['acceptance_zh'], None, None]
        cells(buy, i, vals, YELLOW if r['id'] in ['C01','C02','C03','R17'] else
              LIGHT if i%2==0 else None)
        for col in [1,2,5,6,8]:
            buy.cell(i,col).alignment = Alignment(horizontal='center', vertical='center', wrap_text=True)
        buy.cell(i,5).font = Font(name=FONT, size=14, bold=True, color=GREEN)
        buy.row_dimensions[i].height = row_height(vals, widths, 65)
    last = len(rows)+5
    tab = Table(displayName='ChinaProcurement', ref=f'A5:I{last}')
    tab.tableStyleInfo = TableStyleInfo(name='TableStyleMedium2', showRowStripes=False)
    buy.add_table(tab)
    buy.freeze_panes = 'C6'
    buy.print_title_rows = '1:5'
    buy.print_area = f'A1:I{last}'
    dv = DataValidation(type='whole', operator='between', formula1=0, formula2='$E6', allow_blank=True)
    dv.errorTitle = '数量错误'; dv.error = '请填写0到计划数量之间的整数。'
    dv.showErrorMessage = True; buy.add_data_validation(dv); dv.add(f'H6:H{last}')
    buy.conditional_formatting.add(f'H6:H{last}', FormulaRule(
        formula=['AND(ISNUMBER(H6),H6>=E6)'], fill=PatternFill('solid', fgColor='C6EFCE')))

    widths_ru = [8,21,35,10,74]
    setup(notes, widths_ru)
    banner(notes, 'Назначение и совместимость',
           'Те же ID, что на китайском листе. Номиналы и количества для закупки зафиксированы в 采购清单.',5)
    heading(notes, 4, ['ID','Группа','Компонент / модель','Кол-во','Применение и ограничения'])
    for i, r in enumerate(rows, 5):
        vals=[r['id'],r['group'],r['model'],int(r['quantity']),r['purpose_ru']]
        cells(notes,i,vals,YELLOW if r['id']=='R17' else LIGHT if i%2 else None)
        notes.row_dimensions[i].height=row_height(vals,widths_ru,48)
    notes.freeze_panes='C5'; notes.auto_filter.ref=f'A4:E{len(rows)+4}'
    notes.print_title_rows='1:4'; notes.print_area=f'A1:E{len(rows)+4}'

    setup(refs,[10,36,100])
    banner(refs,'Источники обозначений и характеристик',
           'Проверка 12.12.2026. Ссылки для идентификации товара; это не заказ и не рекомендация неизвестного продавца.',3)
    heading(refs,4,['ID','Модель / тема','Документация или карточка'])
    index=5
    for r in rows:
        if not r['source']:
            continue
        cells(refs,index,[r['id'],r['model'],r['source']])
        refs.cell(index,3).hyperlink=r['source']; refs.cell(index,3).font=Font(name=FONT,size=10,color=GREEN,underline='single')
        refs.row_dimensions[index].height=48;index+=1
    extras=[
        ('C01–C07','MLCC и DC-bias','https://article.murata.com/en-us/article/technical-report-technology-part-2'),
        ('R17/U04','INA226: пределы шунта и шины','https://www.ti.com/lit/ds/symlink/ina226.pdf'),
        ('J04','AMASS XT30U-F','https://www.china-amass.com/public/upload/20240608/810c62b3f7ace2287989748538eb2a6b.pdf'),
        ('J05','Пример CM4 connector в документации Infineon','https://www.infineon.com/assets/row/public/documents/30/44/infineon-cyw9rpiwifibt-evk-evaluation-kit-user-guide-usermanual-en.pdf'),
    ]
    for vals in extras:
        cells(refs,index,vals); refs.cell(index,3).hyperlink=vals[2]
        refs.cell(index,3).font=Font(name=FONT,size=10,color=GREEN,underline='single')
        refs.row_dimensions[index].height=55;index+=1
    refs.freeze_panes='C5'; refs.print_title_rows='1:4';refs.print_area=f'A1:C{index-1}'

    # The buyer-facing sheet opens first; guide remains the leftmost tab.
    wb.active=1
    target=ROOT/'china-purchase-300k.xlsx'
    wb.save(target)
    check=load_workbook(target)
    assert all(ws.sheet_state=='visible' for ws in check)
    assert check['采购清单'].max_row==len(rows)+5
    for i,r in enumerate(rows,6):
        assert check['采购清单'].cell(i,5).value==int(r['quantity'])
        assert check['采购清单'].cell(i,3).value==r['name_zh']
    print(f'{target.name}: {len(rows)} positions, {len(check.sheetnames)} visible sheets; no prices')


if __name__=='__main__':
    main()
