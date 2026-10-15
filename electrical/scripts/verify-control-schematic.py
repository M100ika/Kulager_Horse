"""Check KiCad's exported connectivity, pin map and power isolation topology."""
import json
import subprocess
import tempfile
import xml.etree.ElementTree as ET
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
SCH=ROOT/'electrical/kicad/kulager-control-e1/kulager-control-e1.kicad_sch'
with tempfile.TemporaryDirectory(prefix='kulager-erc-') as tmp:
    net=Path(tmp)/'net.xml';erc=Path(tmp)/'erc.json'
    subprocess.run(['kicad-cli','sch','export','netlist',str(SCH),'--format','kicadxml','-o',str(net)],check=True)
    subprocess.run(['kicad-cli','sch','erc',str(SCH),'--format','json','-o',str(erc)],check=True)
    violations=[v for s in json.loads(erc.read_text())['sheets'] for v in s['violations']]
    assert not violations,violations
    xml=ET.parse(net)
    pins={(n.attrib['ref'],n.attrib['pin']):e.attrib['name'] for e in xml.findall('./nets/net') for n in e.findall('node')}
    data=json.loads((ROOT/'electrical/harness/control-e1-design.json').read_text())
    count=0
    for sheet in data['sheets']:
        for part in sheet['parts']:
            for num,label,expected,typ in part['pins']:
                actual=pins.get((part['ref'],num))
                if expected is not None:assert actual==expected,(part['ref'],num,actual,expected);count+=1
    # Independent expectations: physical transceiver pins and supply separation.
    expected={('U4','1'):'CAN_TX',('U4','4'):'CAN_RX',('U4','7'):'CAN_H',('U4','6'):'CAN_L',('U4','3'):'3V3',('U4','8'):'GND',
              ('U1','GPIO21'):'CAN_TX',('U1','GPIO22'):'CAN_RX',('U1','VIN'):'ESP_5V',('D8','A'):'SAFE24',('D8','K'):'K1_PLUS',
              ('K1','A1'):'K1_PLUS',('BT4','-'):'LI_B3',('U20','B0'):'LI_B0',('U20','B6'):'LI_B6'}
    for p,n in expected.items():assert pins[p]==n,(p,pins[p],n)
    for r in ['R4','R5']:assert {pins[(r,'1')],pins[(r,'2')]}=={'CAN_H','CAN_L'}
    assert pins[('X10','-')]!=pins[('X20','-')]!=pins[('X1','P-')]
    # Traverse real net names across specified conducting elements; K1 must cut
    # every motor feed path even if K2 is welded closed. R1 must not bypass K1.
    def reachable(k1,k2):
        links=[('R1','1','2')]
        if k1:links.append(('K1','1','2'))
        if k2:links.append(('K2','1','2'))
        graph={}
        for r,a,b in links:
            a,b=pins[(r,a)],pins[(r,b)]
            graph.setdefault(a,set()).add(b);graph.setdefault(b,set()).add(a)
        seen={'PACK_FEED'};queue=list(seen)
        while queue:
            for n in graph.get(queue.pop(),set())-seen:seen.add(n);queue.append(n)
        return 'MOTOR_BUS' in seen
    assert not reachable(False,False) and not reachable(False,True)
    assert reachable(True,False) and reachable(True,True)
    assert pins[('K2','1')]==pins[('R1','1')] and pins[('K2','2')]==pins[('R1','2')]
    print(f'PASS: {len(data["sheets"])} sheets; {count} connected terminals; ERC clean; CAN pinout; isolated adapters; K1/precharge topology.')
    print('Scope: connectivity only. Functional passive module symbols do not validate real modules, timing, current ratings or mechanical release.')
