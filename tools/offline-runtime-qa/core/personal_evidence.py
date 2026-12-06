"""Nine fixed personal leaves. Metadata/digests/absence only, never contents."""
import re
PATHS=frozenset(('/opt/usr/cc2-control/cc2-control.conf','/opt/usr/cc2-control.conf','/opt/usr/cc2-control/ui-preferences.json','/opt/usr/cc2-control/material-presets.json','/opt/usr/cc2-control/bed-plates.json','/opt/usr/cc2-control/spools.json','/opt/usr/wifi/wpa_supplicant.conf','/opt/usr/wifi/wpa_supplicant_overlay.conf','/opt/usr/wifi/wpa_supplicant_src.conf'))

def parse(c,text,native,boot):
    if len(text)>16384 or c.one_field(text,'PERSONAL_SNAPSHOT_COMPLETE')!='1' or c.one_field(text,'PERSONAL_NATIVE')!=native or c.one_field(text,'PERSONAL_BOOT')!=boot:raise c.Refused('Personal snapshot is incomplete or native/kernel identity changed.')
    values=re.findall(r'^PERSONAL_SNAPSHOT_BEGIN\r?\n(.*?)^PERSONAL_SNAPSHOT_END\r?$',text,re.M|re.S)
    if len(values)!=1:raise c.Refused('Personal snapshot block is missing or duplicated.')
    rows=values[0].replace('\r\n','\n').splitlines();seen=set()
    for row in rows:
        m=re.fullmatch(r'A (/opt/usr/[A-Za-z0-9_./-]+)|F (/opt/usr/[A-Za-z0-9_./-]+) ([1-9][0-9]*:[0-7]+:[0-9]+:[0-9]+:1) ([0-9a-f]{64})',row)
        if not m:raise c.Refused('Personal snapshot schema is invalid; linked/nonregular/unsafe leaves are not absence.')
        path=m[1]or m[2]
        if path not in PATHS or path in seen:raise c.Refused('Unknown or duplicate personal leaf.')
        seen.add(path)
    if seen!=PATHS:raise c.Refused('A personal leaf/absence observation is missing.')
    data=('\n'.join(sorted(rows))+'\n').encode('ascii')
    return {'snapshot':data,'sha256':c.digest(data),'leaves':len(rows)}
