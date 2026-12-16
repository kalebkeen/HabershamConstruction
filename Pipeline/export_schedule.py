"""Export an MS Project XML schedule to schedule.json for the 4D starter.

Usage: python export_schedule.py <schedule.xml> <out_dir>
Keeps leaf activities under the Construction branch, keyed on UniqueID, with
building / zone / floor parsed from the summary path.
"""
import json, re, sys, datetime, collections
import xml.etree.ElementTree as ET

NS = '{http://schemas.microsoft.com/project}'

def iso_dur_hours(s):
    if not s: return None
    m = re.match(r'PT(\d+)H(\d+)M', s)
    return int(m.group(1)) + int(m.group(2)) / 60 if m else None

def norm(s):
    return re.sub(r'\s+', ' ', (s or '').replace('*', '')).strip()

def building_code(anc):
    """Building key from the summary path: '7'..'15' for apartment buildings, and a
    letter plus the building it is tied to for the small structures (A15, B9, M14, C, D)."""
    for p in anc:
        n = norm(p).lower()
        tied = re.search(r'tied? to (?:bldg\.? )?(\d+)', n)
        if n.startswith('maintenance office'): return 'M' + tied.group(1)
        m = re.search(r'structure ([abcd])\b', n)
        if m: return m.group(1).upper() + (tied.group(1) if tied else '')
        m = re.search(r'bldg\.?\s*(\d+)', n)
        if m: return m.group(1)
    return None

def zone_of(anc):
    """Work zone from the summary path below a building."""
    for p in reversed(anc):
        n = norm(p).lower()
        m = re.search(r'floor\s*(\d)', n)
        if m: return 'FLOOR', int(m.group(1))
        if 'concrete work' in n: return 'CONCRETE', 0
        if 'exterior work' in n: return 'EXTERIOR', None
        if 'completion' in n: return 'COMPLETION', None
    return 'STRUCTURE', None

def main(path, out_dir):
    proj = {}
    tasks = []
    for ev, el in ET.iterparse(path, events=('end',)):
        tag = el.tag.replace(NS, '')
        if tag in ('Name', 'Title', 'StartDate', 'FinishDate', 'CurrentDate', 'StatusDate') and tag not in proj:
            proj[tag] = el.text
        if tag == 'Task':
            t = {k: el.findtext(NS + k) for k in ('UID', 'ID', 'Name', 'OutlineLevel', 'OutlineNumber', 'Summary', 'Milestone',
                                                   'Start', 'Finish', 'Duration', 'PercentComplete', 'ActualStart', 'ActualFinish',
                                                   'Critical', 'TotalSlack', 'Manual')}
            bl = el.find(NS + 'Baseline')
            t['BLStart'] = bl.findtext(NS + 'Start') if bl is not None else None
            t['BLFinish'] = bl.findtext(NS + 'Finish') if bl is not None else None
            t['preds'] = [p.findtext(NS + 'PredecessorUID') for p in el.findall(NS + 'PredecessorLink')]
            tasks.append(t)
            el.clear()
        elif tag in ('Assignment', 'Resource', 'TimephasedData'):
            el.clear()

    # walk the outline to give each task its summary path
    path_stack = []
    acts, skipped = [], collections.Counter()
    for t in tasks:
        lvl = int(t['OutlineLevel']) if t['OutlineLevel'] else None
        if lvl is None or not t['Name']:
            skipped['no name or level'] += 1; continue
        path_stack = path_stack[:lvl]
        if t['Summary'] == '1':
            while len(path_stack) < lvl: path_stack.append(None)
            path_stack = path_stack[:lvl] + [norm(t['Name'])]
            continue
        if lvl == 0: continue
        anc = [p for p in path_stack if p]
        section = anc[1] if len(anc) > 1 else (anc[0] if anc else '')
        if not section.lower().startswith('construction'):
            skipped['buyout and other non-construction'] += 1; continue
        group = anc[2] if len(anc) > 2 else ''
        building = building_code(anc[2:])
        if building:
            zone, floor = zone_of(anc[2:])
        else:
            floor = None
            building = {'permitting': 'PERMIT', 'mobilization': 'MOB'}.get(group.split()[0].lower() if group else '', 'SITE')
            zone = (anc[3] if len(anc) > 3 else group).upper()
        hours = iso_dur_hours(t['Duration'])
        acts.append({
            'uid': int(t['UID']), 'id': int(t['ID']), 'wbs': t['OutlineNumber'], 'name': norm(t['Name']),
            'path': anc[2:], 'building': building, 'zone': zone, 'floor': floor,
            'milestone': t['Milestone'] == '1', 'manual': t['Manual'] == '1',
            'baseline_start': t['BLStart'], 'baseline_finish': t['BLFinish'],
            'start': t['Start'], 'finish': t['Finish'],
            'actual_start': t['ActualStart'], 'actual_finish': t['ActualFinish'],
            'pct': int(t['PercentComplete'] or 0), 'duration_days': round(hours / 8, 2) if hours is not None else None,
            'critical': t['Critical'] == '1', 'predecessors': [int(p) for p in t['preds'] if p],
        })
    out = {
        'project': {'name': proj.get('Title') or proj.get('Name'), 'source_file': re.split(r'[\\/]', path)[-1],
                    'start': proj.get('StartDate'), 'finish': proj.get('FinishDate'),
                    'data_date': proj.get('StatusDate') or proj.get('CurrentDate'),
                    'exported': datetime.datetime.now().isoformat(timespec='seconds'), 'key': 'MS Project UniqueID'},
        'activities': acts,
    }
    json.dump(out, open(f'{out_dir}/schedule.json', 'w'), indent=1)
    print(f'{len(acts)} construction activities exported; skipped: {dict(skipped)}')
    print('by building:', dict(collections.Counter(a['building'] for a in acts)))

if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
