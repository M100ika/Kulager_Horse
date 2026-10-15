"""Generate an editable KiCad 9 system/wiring schematic and connection tables.

Module symbols deliberately use FUNCTIONAL terminal names, not invented PCB
footprints. Discrete IC pin numbers are physical. E1 is a design for review,
not a fabricated PCB or a certified safety circuit.
"""
import csv
import json
import math
import uuid
from pathlib import Path

ROOT=Path(__file__).resolve().parents[2]
OUT=ROOT/'electrical/kicad/kulager-control-e1';OUT.mkdir(parents=True,exist_ok=True)
PROJECT='kulager-control-e1'
NS=uuid.UUID('33b4a510-98ed-4eb1-8c0e-178900ec37a3')
def uid(s):return str(uuid.uuid5(NS,s))
def q(s):return json.dumps(str(s),ensure_ascii=False)
def effects(size=1.1,justify='',hide=False):
    return f'(effects (font (size {size} {size})) '+(f'(justify {justify}) ' if justify else '')+('(hide yes)' if hide else '')+')'
ROOT_ID=uid('root')
SHEETS=[];COMPONENTS=[]

def sheet(name,title,notes):
    s={'name':name,'title':title,'notes':notes,'parts':[]};SHEETS.append(s);return s
def part(s,ref,value,pins,note='',kind='module'):
    # Pin tuple: terminal number/name, displayed function, net, electrical type.
    normalized=[(str(p[0]),p[1],p[2],p[3] if len(p)>3 else 'passive') for p in pins]
    c={'ref':ref,'value':value,'pins':normalized,'note':note,'kind':kind,'sheet':s['name']}
    s['parts'].append(c);COMPONENTS.append(c);return c
def two(s,ref,value,a,b,note='',names=('1','2')):
    return part(s,ref,value,[(names[0],names[0],a),(names[1],names[1],b)],note,'discrete')

p=sheet('power','01 / Питание двух приводов',[
 'E1: 2x12V HR OR 2x3S Turnigy. ONE battery adapter at a time. Charge disconnected.',
 'K1 isolates BOTH precharge and bypass paths. R1 cannot bypass emergency isolation.',
 'D1 blocks regenerative current into batteries. U5/R2 braking branch is REQUIRED, specification pending.',
 'Fuse values are initial bench limits, NOT full-power motor ratings. Common GND is a star bus.' ])
part(p,'X1','POWER INPUT / one adapter',[('P+','PACK +','PACK_RAW'),('P-','PACK -','GND')],'Keyed connector >=40A DC; never connect both adapters')
two(p,'F1','30A DC fuse','PACK_RAW','PACK_FUSED','At pack outlet; verify DC interrupt capacity')
two(p,'S0','MAIN DISCONNECT >=40A DC','PACK_FUSED','PACK_SW','Service disconnect, not a GPIO command')
part(p,'D1','STPS60100CT / reverse-current block',[('1','A1','PACK_SW'),('3','A2','PACK_SW'),('2','K / tab','PACK_FEED')],'Anodes parallel; heatsink; verify losses at measured current','discrete')
part(p,'K1','DC ISOLATION CONTACTOR',[('1','NO in','PACK_FEED'),('2','NO out','PRECHARGE_IN'),('A1','24V coil +','K1_PLUS'),('A2','coil -','GND'),('21','mirror NC','EDM_START'),('22','mirror NC','EDM_MID')],'>=60VDC / >=40A; 24V coil; verified mirror auxiliary')
two(p,'R1','100R / 25W pulse-rated','PRECHARGE_IN','MOTOR_BUS','Precharge; validate bus capacitance and pulse energy')
part(p,'K2','PRECHARGE BYPASS CONTACTOR',[('1','NO in','PRECHARGE_IN'),('2','NO out','MOTOR_BUS'),('A1','24V coil +','SAFE24'),('A2','coil -','K2_LOW'),('21','mirror NC','EDM_MID'),('22','mirror NC','EDM_END'),('13','isolated NO','3V3'),('14','NO feedback','K2_FB')],'>=60VDC / >=40A; 24V coil; separate NC+NO feedback')
two(p,'F2','15A DC / motor L','MOTOR_BUS','MOTOR_L_PLUS')
two(p,'F3','15A DC / motor R','MOTOR_BUS','MOTOR_R_PLUS')
for ref,side in [('M1','L'),('M2','R')]:
    part(p,ref,'CubeMars AK80-64 Kv80 '+side,[('P+','DC +','MOTOR_'+side+'_PLUS'),('P-','DC -','GND'),('H','CAN H','CAN_H'),('L','CAN L','CAN_L'),('REF','CAN reference','GND')],
         'Functional terminals: verify actual plug pin order; IDs 4 and 5 proposed')
two(p,'C1','1000uF / 63V low ESR','MOTOR_BUS','GND','Bulk at distribution; add driver input capacitance','+-')
two(p,'R3','2k2 / 2W bleeder','MOTOR_BUS','GND','Residual charge remains after K1 opens')
part(p,'U5','BRAKE CHOPPER / REQUIRED',[('DC+','bus +','MOTOR_BUS'),('DC-','bus -','GND'),('BR','switched resistor','BRAKE_LOW')],
     'Autonomous, powered by bus; ON ~30V, OFF ~28V; >=60V/5A; NOT SELECTED')
two(p,'R2','10R / 150W brake resistor','MOTOR_BUS','BRAKE_LOW','~90W at 30V; pulse energy, cooling and chopper MUST be validated')
two(p,'F4','2A DC / logic','PACK_SW','LOGIC_IN')
part(p,'U2','5V BUCK / D36V50F5',[('VIN','input','LOGIC_IN'),('GND','return','GND'),('VOUT','5V output','5V')],'Pololu #4091; 5.5-50V input; output current thermally limited')
two(p,'F5','5A DC / actuators','PACK_SW','AUX_IN')
part(p,'U3','24V REGULATED AUX',[('VIN+','input +','AUX_IN'),('VIN-','input -','GND'),('VOUT+','24V output','24V'),('VOUT-','output return','GND')],
     'Buck-boost reference DDR-60G-24, 9-36V in, 24V/2.5A; coil budget <=60W')
two(p,'C2','470uF / 10V','5V','GND')

b=sheet('batteries','02 / Два сменных аккумуляторных адаптера',[
 'LEFT: HR5.8-12 pair in SERIES, 24V nominal. RIGHT: Turnigy 3S pair in SERIES, 6S 22.2V / 25.2V full.',
 'X10 OR X20 mates with X1; X11 OR X21 mates with X2. No electrical connection between adapters.',
 'For LiPo: B0...B6 are cell taps, NOT all grounds! Upper 3S balance negative is midpoint B3.',
 'Charge each pack separately after disconnecting power-series AND balance interconnects from this adapter.' ])
part(b,'BT1','HR5.8-12 / lower 12V',[('-','negative','PB_NEG'),('+','positive','PB_LOW_PLUS')],'Capacity and charge limits: confirm manufacturer and case label')
two(b,'F10','30A near BT1 +','PB_LOW_PLUS','PB_MID')
part(b,'BT2','HR5.8-12 / upper 12V',[('-','negative','PB_MID'),('+','positive','PB_HIGH_PLUS')])
two(b,'F11','30A near BT2 +','PB_HIGH_PLUS','PB_POS')
part(b,'U10','2x12V BATTERY MONITOR',[('0','lower -','PB_NEG'),('MID','midpoint','PB_MID'),('24','upper +','PB_POS'),('OK1','healthy NO contact','PB_OK_A'),('OK2','healthy NO contact','PB_OK_B')],
     'Monitor BOTH 12V blocks; isolated dry contact closed only while healthy; NOT SELECTED')
part(b,'X10','PB POWER ADAPTER OUT',[('+','mate X1 P+','PB_POS'),('-','mate X1 P-','PB_NEG')],'Only one adapter can be fitted')
part(b,'X11','PB HEALTH PILOT OUT',[('1','mate X2.1','PB_OK_A'),('2','mate X2.2','PB_OK_B')])
part(b,'BT3','Turnigy 3S 5000mAh / lower',[('-','negative / B0','LI_B0'),('C1','cell 1 tap','LI_B1'),('C2','cell 2 tap','LI_B2'),('+','positive / B3','LI_LOW_PLUS')],'11.1V nominal /12.6V full; use JST-XH taps only for monitoring')
two(b,'F20','30A near BT3 +','LI_LOW_PLUS','LI_B3')
part(b,'BT4','Turnigy 3S 5000mAh / upper',[('-','negative / B3','LI_B3'),('C1','cell 4 tap','LI_B4'),('C2','cell 5 tap','LI_B5'),('+','positive / B6','LI_HIGH_PLUS')])
two(b,'F21','30A near BT4 +','LI_HIGH_PLUS','LI_B6')
part(b,'U20','6S LiPo BMS + cell monitor',[(f'B{i}',f'cell tap {i}',f'LI_B{i}') for i in range(7)]+[
    ('P+','protected +','LI_POS'),('P-','protected -','LI_NEG'),('OK1','healthy NO contact','LI_OK_A'),('OK2','healthy NO contact','LI_OK_B')],
    '4.20V/cell LiPo, >=30A continuous, per-cell UV/OV/temperature; dry contact may need separate monitor; NOT SELECTED')
part(b,'X20','LiPo POWER ADAPTER OUT',[('+','mate X1 P+','LI_POS'),('-','mate X1 P-','LI_NEG')])
part(b,'X21','LiPo HEALTH PILOT OUT',[('1','mate X2.1','LI_OK_A'),('2','mate X2.2','LI_OK_B')])

c=sheet('esp32-can','03 / ESP32 DevKit V1 и CAN',[
 'U1 uses functional GPIO labels, NOT header ordinal numbers. For classic ESP32-WROOM DevKit V1.',
 'ESP32 TWAI TX=GPIO21 -> SN65HVD230 D; RX=GPIO22 <- R. 3.3V logic. CAN 1Mbps.',
 'Bus: controller [120R] -- short tap to motor L -- motor R [120R]. Exactly two terminators.',
 'Project bench note: suspect CAN IN on one motor; use tested CAN OUT and external T harness.' ])
gpio={21:('CAN TX','CAN_TX','output'),22:('CAN RX','CAN_RX','input'),25:('WD heartbeat','HEARTBEAT','output'),26:('permit','PERMIT','output'),
 4:('K2 command','K2_CMD','output'),13:('clutch command','CLUTCH_CMD','output'),14:('K2 feedback','K2_FB','input'),36:('safety feedback','SAFE_FB','input'),
 32:('HX L data','HX_L_DATA','input'),33:('HX L clock','HX_L_CLK','output'),34:('HX R data','HX_R_DATA','input'),27:('HX R clock','HX_R_CLK','output'),
 18:('SPI clock','SPI_CLK','output'),23:('SPI MOSI','SPI_MOSI','output'),19:('SPI MISO','SPI_MISO','input'),16:('encoder L CS','ENC_L_CS','output'),
 17:('encoder R CS','ENC_R_CS','output'),35:('pack ADC','VBAT_ADC','input'),39:('motor bus ADC','VBUS_ADC','input')}
pins=[('VIN','5V / VIN','ESP_5V'),('3V3','3V3 output','3V3'),('GND','all GND pins','GND')]+[(f'GPIO{k}',f'IO{k} {v[0]}',v[1],v[2]) for k,v in gpio.items()]
part(c,'U1','ESP32 DevKit V1 / WROOM-32',pins,'Unused pins not drawn; do not apply 12-24V to VIN; GPIO numbers are silk-screen labels')
two(c,'JP1','RUN POWER LINK','5V','ESP_5V','Open before connecting ordinary USB; no simultaneous USB and VIN power')
part(c,'U4','SN65HVD230D',[('1','D / TX','CAN_TX','input'),('4','R / RX','CAN_RX','output'),('3','VCC','3V3'),('2','GND','GND'),('7','CANH','CAN_H'),('6','CANL','CAN_L'),('8','RS','GND'),('5','VREF',None)],
     'RS grounded for high-speed mode; VREF not connected; no 5V TJA1050 substitution','discrete')
two(c,'R4','120R / controller end','CAN_H','CAN_L')
two(c,'R5','120R / motor R end','CAN_H','CAN_L','Physically at far end, not next to R4')
two(c,'C3','100nF / U4','3V3','GND')
two(c,'C4','10uF / CAN supply','3V3','GND')
two(c,'R6','10k CAN TX pull-up','3V3','CAN_TX','Recessive state during ESP32 boot')
part(c,'D2','CAN ESD / PESD2CAN',[('H','CAN H','CAN_H'),('L','CAN L','CAN_L'),('G','GND','GND')],'Verify selected package pinout; place at external connector')
part(c,'X3','CAN HARNESS',[('1','CAN H','CAN_H'),('2','CAN L','CAN_L'),('3','reference GND','GND')],'Twisted pair H/L, short stubs; motor supply returns use separate power wires')

s=sheet('safety','04 / Аппаратное разрешение и контроль связи',[
 'SR1 is a REQUIRED selected safety-relay module: dual channel, monitored manual reset, EDM, no auto-reset.',
 'SR1 terminal names below are FUNCTIONAL requirements, not a claimed pinout of a specific product.',
 'WD output pulses on fault: SR1 must LATCH OFF; otherwise timeout can cause automatic re-energization.',
 'S1 is latching E-stop 2NC; S2 is held-to-run 2NO. Open wire removes permission. No software bypass.' ])
part(s,'U6','TPS3431 / 200ms watchdog',[('1','VDD','3V3'),('2','CWD','WD_TIME'),('3','EN','PERMIT','input'),('4','GND','GND'),('5','SET1','3V3'),('6','WDI','HEARTBEAT','input'),('7','WDO_N','WD_OK','open_collector'),('8','ENOUT','WD_OK','open_collector'),('EP','thermal pad','GND')],
     'WDO+ENOUT wired together; falling edge WDI each 50ms from healthy control task','discrete')
two(s,'R7','10k / 200ms setting','3V3','WD_TIME')
two(s,'R8','10k WD pull-up','3V3','WD_OK')
two(s,'R9','10k PERMIT pull-down','PERMIT','GND')
two(s,'R10','10k WDI pull-down','HEARTBEAT','GND')
two(s,'C5','100nF / watchdog','3V3','GND')
part(s,'K3','WATCHDOG RELAY 5V / 2NO',[('A1','coil +','5V'),('A2','coil -','WD_RELAY_LOW'),('13','NO contact 1','CH1_D'),('14','NO contact 1','CH1_RETURN'),('23','NO contact 2','CH2_C'),('24','NO contact 2','CH2_RETURN')],
     '2 independent dry NO contacts; coil <=100mA; contact positions not package pin numbers')
part(s,'Q1','AO3400A',[('1','G','WD_GATE'),('2','S','GND'),('3','D','WD_RELAY_LOW')],'3.3V gate; drives only 5V K3 coil','discrete')
two(s,'R11','100R / Q1 gate','WD_OK','WD_GATE')
two(s,'R12','100k gate pull-down','WD_GATE','GND')
two(s,'D3','SS14 / K3 flyback','WD_RELAY_LOW','5V',names=('A','K'))
part(s,'SR1','SAFETY RELAY / select module',[('A1','24V supply','24V'),('A2','return','GND'),('CH1+','channel 1 source','CH1_SOURCE'),('CH1-','channel 1 return','CH1_RETURN'),
 ('CH2+','channel 2 source','CH2_SOURCE'),('CH2-','channel 2 return','CH2_RETURN'),('RST+','reset source','RESET_SOURCE'),('RST-','reset return','RESET_RETURN'),
 ('EDM+','feedback source','EDM_START'),('EDM-','feedback return','EDM_END'),('13','NO output 1','24V'),('14','NO output 1','SAFE_STAGE'),('23','NO output 2','SAFE_STAGE'),('24','NO output 2','SAFE24'),
 ('33','status dry NO','3V3'),('34','status dry NO','SAFE_FB')],
 'Monitored reset and contactor feedback mandatory; functional interface, manufacturer terminal mapping TBD')
part(s,'S1','LATCHING E-STOP / 2NC',[('11','NC1','CH1_SOURCE'),('12','NC1','CH1_A'),('21','NC2','CH2_SOURCE'),('22','NC2','CH2_A')])
part(s,'S2','HELD-TO-RUN / 2NO',[('13','NO1','CH1_A'),('14','NO1','CH1_B'),('23','NO2','CH2_A'),('24','NO2','CH2_C')],'Release or cable break disables both channels')
part(s,'X2','BATTERY HEALTH PILOT',[('1','to selected monitor OK1','CH1_B'),('2','from monitor OK2','CH1_D')],'No adapter/monitor -> open -> no arm; do not fit permanent jumper')
two(s,'S3','MANUAL RESET / momentary NO','RESET_SOURCE','RESET_RETURN','Monitored by SR1; held reset must not auto-restart')
two(s,'R13','10k SAFE_FB pull-down','SAFE_FB','GND')
two(s,'R14','10k K2_FB pull-down','K2_FB','GND')
two(s,'D4','SS54 / K1 coil flyback','GND','K1_PLUS','Local K1 flyback, isolated from clutch supply by D8',names=('A','K'))
two(s,'D8','SS510 / coil isolation','SAFE24','K1_PLUS','100V diode prevents D4 slowing clutch release',names=('A','K'))

d=sheet('coil-drivers','05 / Ключи контактора и муфт',[
 'Coils fed by SAFE24 only. Hardware emergency chain cuts coil power even if a GPIO stays high.',
 'IRL540N gates driven at 5V via AHCT buffers. Do not rely on unspecified 3.3V MOSFET conduction.',
 'SMBJ33CA are bidirectional coil clamps. Coil energy, repetition and peak VDS require bench validation.',
 'Normally DISENGAGED clutches: unpowered -> drum released. Their mechanical function is not provided by electronics.' ])
for i,(cmd,low,label) in enumerate([('K2_CMD','K2_LOW','K2'),('CLUTCH_CMD','CLUTCH_LOW','CL1+CL2')]):
    part(d,'U'+str(7+i),'SN74AHCT1G125',[('1','OE_N','GND'),('2','A',cmd,'input'),('3','GND','GND'),('4','Y','GATE5_'+str(i),'output'),('5','VCC','5V')],label+' gate driver','discrete')
    two(d,'R'+str(15+i*3),'100R gate','GATE5_'+str(i),'MOS_GATE_'+str(i))
    two(d,'R'+str(16+i*3),'10k gate pull-down','MOS_GATE_'+str(i),'GND')
    two(d,'R'+str(17+i*3),'10k command pull-down',cmd,'GND')
    part(d,'Q'+str(2+i),'IRL540N / 100V',[('1','G','MOS_GATE_'+str(i)),('2','D / tab',low),('3','S','GND')],label+' low-side switch; verify thermal design','discrete')
    two(d,'C'+str(6+i),'100nF / buffer','5V','GND')
two(d,'D5','SMBJ33CA / K2 coil','SAFE24','K2_LOW','Bidirectional TVS, at coil terminals')
two(d,'F6','2A / clutch branch','SAFE24','CLUTCH_PLUS','Initial value; select from actual coil current')
part(d,'CL1','LEFT RELEASE CLUTCH',[('+','24V coil +','CLUTCH_PLUS'),('-','coil -','CLUTCH_LOW')],'Not selected: normally disengaged, power-to-engage')
part(d,'CL2','RIGHT RELEASE CLUTCH',[('+','24V coil +','CLUTCH_PLUS'),('-','coil -','CLUTCH_LOW')],'Both controlled together; independent mechanical manual release retained')
two(d,'D6','SMBJ33CA / CL1','CLUTCH_PLUS','CLUTCH_LOW','At left coil; do not replace with slow diode without release timing check')
two(d,'D7','SMBJ33CA / CL2','CLUTCH_PLUS','CLUTCH_LOW','At right coil')

t=sheet('sensors','06 / Датчики натяжения, положения и напряжения',[
 'HX711 modules are a low-cost BENCH option, set RATE=80SPS. Not a 200Hz force-feedback sensor.',
 'SparkFun HX711: analog VCC=5V, digital VDD=3V3. Single-VCC clones must be checked for 3.3V output levels.',
 'AS5048A SPI modules must be 3.3V-compatible. Encoder is on the drum AFTER the release clutch.',
 'Voltage dividers are for this 24V/6S design only; validate ADC calibration and transients before use.' ])
for side,ref,clk,data,cs in [('L','U9','HX_L_CLK','HX_L_DATA','ENC_L_CS'),('R','U11','HX_R_CLK','HX_R_DATA','ENC_R_CS')]:
    part(t,ref,'HX711 module '+side,[('VCC','analog supply','5V'),('VDD','digital supply','3V3'),('GND','GND','GND'),('DAT','data',data,'output'),('CLK','clock',clk,'input'),
        ('E+','bridge excitation +','EXC_'+side),('E-','bridge excitation -','GND'),('A+','signal +','FORCE_'+side+'_P'),('A-','signal -','FORCE_'+side+'_N')],
        'Reference SparkFun SEN-13879; RATE=80SPS; bridge E+ from module, not directly 5V')
    part(t,'LC'+('1' if side=='L' else '2'),'LOAD CELL '+side,[('E+','excitation +','EXC_'+side),('E-','excitation -','GND'),('S+','signal +','FORCE_'+side+'_P'),('S-','signal -','FORCE_'+side+'_N')],'Range and installation pending force limits; no guessed wire colours')
    part(t,'U'+('12' if side=='L' else '13'),'AS5048A module '+side,[('VCC','3.3V','3V3'),('GND','GND','GND'),('CLK','SPI clock','SPI_CLK','input'),('MOSI','SPI MOSI','SPI_MOSI','input'),
        ('MISO','SPI MISO','SPI_MISO','tri_state'),('CS','chip select',cs,'input')],'Verify breakout voltage mode and magnet alignment')
two(t,'R21','10k encoder L CS pull-up','3V3','ENC_L_CS')
two(t,'R22','10k encoder R CS pull-up','3V3','ENC_R_CS')
for i,(net,adc) in enumerate([('PACK_SW','VBAT_ADC'),('MOTOR_BUS','VBUS_ADC')]):
    two(t,'R'+str(23+i*3),'100k 1% upper',net,'VDIV_'+str(i))
    two(t,'R'+str(24+i*3),'10k 1% lower','VDIV_'+str(i),'GND')
    two(t,'R'+str(25+i*3),'1k ADC series','VDIV_'+str(i),adc)
    two(t,'C'+str(8+i),'100nF ADC filter',adc,'GND')
two(t,'C10','10uF / sensor rail','3V3','GND')

# Deterministic KiCad embedded library, 20 component cells per A2 sheet.
for s in SHEETS:
    assert len(s['parts'])<=20,(s['name'],len(s['parts']))
refs=[c['ref'] for c in COMPONENTS];assert len(refs)==len(set(refs))

def symbol_lib(c):
    name='Kulager:'+c['ref'];n=len(c['pins']);rows=math.ceil(n/2);h=max(7.62,(rows+1)*2.54)
    body=f'(symbol {q(name)} (pin_names (offset 1.016)) (in_bom yes) (on_board no) '
    body+=f'(property "Reference" {q(c["ref"])} (at 0 {h+4} 0) {effects()}) '
    body+=f'(property "Value" {q(c["value"])} (at 0 {h+1.5} 0) {effects()}) '
    body+=f'(symbol {q(c["ref"]+"_0_1")} (rectangle (start -25.4 {h}) (end 25.4 {-h}) (stroke (width .254) (type default)) (fill (type background)))) '
    pin_positions=[];body+=f'(symbol {q(c["ref"]+"_1_1")} '
    for j,(num,label,net,typ) in enumerate(c['pins']):
        side=0 if j<rows else 1;k=j if side==0 else j-rows
        yy=(rows-1)*2.54-k*5.08;xx=-30.48 if side==0 else 30.48;angle=0 if side==0 else 180
        body+=f'(pin {typ} line (at {xx} {yy} {angle}) (length 5.08) (name {q(label)} {effects(.95)}) (number {q(num)} {effects(.85)})) '
        pin_positions.append((num,net,xx,yy,side))
    return body+'))',h,pin_positions

def text_obj(txt,x,y,size=1.5):return f'(text {q(txt)} (at {x} {y} 0) {effects(size,"left")} (uuid {q(uid(txt+str(x)+str(y)))}))'

library_symbols=[]
for si,s in enumerate(SHEETS):
    sid=ROOT_ID if si==0 else uid('sheet-'+s['name'])
    parent_path='/'+ROOT_ID if si==0 else '/'+ROOT_ID+'/'+uid('child-'+s['name'])
    name=PROJECT if si==0 else s['name']
    libs=[];objects=[]
    for i,c in enumerate(s['parts']):
        col=i%4;row=i//4;x=76.2+col*139.7;y=76.2+row*68.58
        lib,h,pins=symbol_lib(c);libs.append(lib);library_symbols.append(lib.replace('"Kulager:'+c['ref']+'"','"'+c['ref']+'"',1));oid=uid(c['ref'])
        inst=f'(symbol (lib_id {q("Kulager:"+c["ref"])}) (at {x} {y} 0) (unit 1) (in_bom yes) (on_board no) (dnp no) (uuid {q(oid)}) '
        inst+=f'(property "Reference" {q(c["ref"])} (at {x} {y-h-6.35} 0) {effects(1.5)}) '
        inst+=f'(property "Value" {q(c["value"])} (at {x} {y-h-2.54} 0) {effects(1.15)}) '
        inst+=f'(property "Footprint" "" (at {x} {y} 0) {effects(hide=True)}) '
        inst+=f'(property "Description" {q(c["note"])} (at {x} {y} 0) {effects(hide=True)}) '
        for num,net,xx,yy,side in pins:inst+=f'(pin {q(num)} (uuid {q(uid(c["ref"]+"pin"+num))})) '
        inst+=f'(instances (project {q(PROJECT)} (path {q(parent_path)} (reference {q(c["ref"])}) (unit 1)))))'
        objects.append(inst)
        for num,net,xx,yy,side in pins:
            px=round(x+xx,4);py=round(y-yy,4);ex=round(px+(-7.62 if side==0 else 7.62),4)
            if net is None:objects.append(f'(no_connect (at {px} {py}) (uuid {q(uid(c["ref"]+num+"nc"))}))');continue
            objects.append(f'(wire (pts (xy {px} {py}) (xy {ex} {py})) (stroke (width 0) (type default)) (uuid {q(uid(c["ref"]+num+"wire"))}))')
            # Global label angle determines the connection direction; text placed outward.
            angle=0 if side==0 else 180
            objects.append(f'(global_label {q(net)} (shape passive) (at {ex} {py} {angle}) {effects(.95,"right" if side==0 else "left")} (uuid {q(uid(c["ref"]+num+"label"))}))')
    objects.append(text_obj(s['title'],12.7,12.7,3))
    for n,line in enumerate(s['notes']):objects.append(text_obj(line,12.7,20.32+n*4.0,1.4))
    if si==0:
        for n,child in enumerate(SHEETS[1:]):
            sx=20.32+n*111.76;sy=383.54;child_id=uid('child-'+child['name'])
            objects.append(f'(sheet (at {sx} {sy}) (size 101.6 12.7) (fields_autoplaced) (stroke (width .1524) (type solid)) (fill (color 0 0 0 0)) (uuid {q(child_id)}) '
             f'(property "Sheetname" {q(child["title"])} (at {sx} {sy-1.27} 0) {effects(1.0,"left")}) '
             f'(property "Sheetfile" {q(child["name"]+".kicad_sch")} (at {sx} {sy+13.97} 0) {effects(1.0,"left")}) '
             f'(instances (project {q(PROJECT)} (path {q("/"+ROOT_ID)} (page {q(n+2)})))))')
    doc=f'(kicad_sch (version 20250114) (generator "eeschema") (uuid {q(sid)}) (paper "A2") '
    doc+=f'(title_block (title {q(s["title"])}) (date "2026-10-15") (rev "E1 REVIEW") (company "KULAGER") (comment 1 "System wiring schematic. No PCB footprints. TBD modules require selection.")) '
    doc+='(lib_symbols '+''.join(libs)+') '+''.join(objects)
    if si==0:doc+=f'(sheet_instances (path "/" (page "1"))) '
    doc+=')\n';(OUT/(name+'.kicad_sch')).write_text(doc)

(OUT/'kulager-system.kicad_sym').write_text('(kicad_symbol_lib (version 20241209) (generator "kicad_symbol_editor") '+''.join(library_symbols)+')\n')
(OUT/(PROJECT+'.kicad_pro')).write_text('{}\n')
(OUT/'sym-lib-table').write_text('(sym_lib_table (version 7) (lib (name "Kulager") (type "KiCad") (uri "${KIPRJMOD}/kulager-system.kicad_sym") (options "") (descr "Kulager E1 functional module symbols")))\n')

data=ROOT/'electrical/harness/control-e1-connections.csv'
with data.open('w') as f:
    w=csv.writer(f);w.writerow(['sheet','reference','component','terminal','function','net','electrical_type'])
    for c in COMPONENTS:
        for num,label,net,typ in c['pins']:w.writerow([c['sheet'],c['ref'],c['value'],num,label,net or 'NC',typ])
with (ROOT/'electrical/bom/control-e1-bom.csv').open('w') as f:
    w=csv.writer(f);w.writerow(['reference','description','quantity','note'])
    for c in COMPONENTS:w.writerow([c['ref'],c['value'],1,c['note']])
(ROOT/'electrical/harness/control-e1-design.json').write_text(json.dumps({'sheets':SHEETS,'gpio':gpio},indent=2,ensure_ascii=False))
print('Generated',len(SHEETS),'sheets,',len(COMPONENTS),'components')
