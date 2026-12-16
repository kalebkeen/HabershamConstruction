"""Link element records to schedule activities with the rules in activity_rules.csv.

Usage: python link_elements.py <elements.json> <schedule.json> <activity_rules.csv> <out_dir>

Works on any elements.json that follows docs/REGISTRY.md, so the real plan generator can
replace the placeholder geometry and keep this step. Writes elements.json (with links),
schedule.json (with task types) and link_report.json to out_dir.

Link key: (building, level, category). An activity's level comes from its schedule zone:
Floor N -> "L<N>", Concrete Work -> "F0", everything else (exterior, roof, completion,
pavilion structure, site) -> "EX". CATEGORY_LEVEL pins a category to one level.
"""
import collections, csv, json, re, sys

CATEGORY_LEVEL = {'stem_wall': 'F0'}
SITE_BUILDINGS = ('SITE', 'MOB', 'PERMIT')
PHASE = re.compile(r'\b(?:PH|PHASE\s*)(\d|I{1,3})\b', re.I)
import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from finish_colors import PAINT, SIDING
FINISH_COLORS = {('drywall', 'taped'): '#e2e5e8', ('drywall', 'primed'): '#f3f3f0', **{(c, 'painted'): v for c, v in PAINT.items()}}
SITE_WIDE = {'building_pad'}       # one site activity builds these for every building
# Temporary parts stay until these activities finish
FALLBACK = {'fire_line': ('under_slab_plumbing',), 'bike_racks': ('mailboxes', 'struct_trim', 'struct_roof'), 'struct_gates': ('struct_trim', 'pavilion_structure'), 'struct_footing': ('struct_slab',)}
UNTIL = {'temp_fence': r'^final grade$', 'silt_fence': r'^remove temporary erosion'}
GRADING = ((r'^cut/fill', 0, .7), (r'^rough grade entire', .7, 1))
LAWN = r'^landscaping$'


def load_rules(path):
    rules = []
    for row in csv.DictReader(open(path, newline='')):
        pat = (row['pattern'] or '').strip()
        if not pat or pat.startswith('#'):
            continue
        fields = {k: (row[k] or '').strip() or None for k in ('task_type', 'trade', 'category', 'role', 'state')}
        rules.append(dict(rx=re.compile(pat, re.I), pattern=pat, **fields))
    return rules


def classify(name, rules):
    for r in rules:
        if r['rx'].search(name):
            return r
    return None


def level_of(act, category):
    if act['building'] in SITE_BUILDINGS:
        return 'SITE', 'EX'
    if category in CATEGORY_LEVEL:
        return act['building'], CATEGORY_LEVEL[category]
    if act['zone'] == 'FLOOR':
        return act['building'], f"L{act['floor']}"
    if act['zone'] == 'CONCRETE':
        return act['building'], 'F0'
    return act['building'], 'EX'


def classify_activities(acts, rules):
    """Adds task_type, trade, category, role, state and rule to each activity."""
    for a in acts:
        r = classify(a['name'], rules)
        for k in ('task_type', 'trade', 'category', 'role', 'state'):
            a[k] = r[k] if r else None
        a['task_type'] = a['task_type'] or 'unclassified'
        a['rule'] = r['pattern'] if r else None
    return acts


def tracked_keys(acts):
    """(building, level, category) for every category the schedule covers."""
    keys = set()
    for a in acts:
        for c in (a.get('category') or '').split(';'):
            if c:
                keys.add(level_of(a, c) + (c,))
    return keys


def link(elements, acts):
    idx = collections.defaultdict(list)
    for a in acts:
        for c in (a.get('category') or '').split(';'):
            if c:
                idx[level_of(a, c) + (c,)].append(a)
    groups = collections.defaultdict(list)
    for el in elements:
        el['links'] = []
        groups[(el['building'], el['level'], el['category'])].append(el)
    for key, els in groups.items():
        if key[2] in SITE_WIDE: key = ('SITE', 'EX', key[2])
        # order each group along x, then z, so one activity sweeps across its elements
        els.sort(key=lambda e: (e['center'][0], e['center'][2], e['center'][1]))
        acts_k = idx.get(key, [])
        # phased activities (Landscape PH1, PH2) split the group between them in order
        phased = [a for a in acts_k if a['role'] == 'build' and PHASE.search(a['name'])]
        phased.sort(key=lambda a: PHASE.search(a['name']).group(1))
        for i, el in enumerate(els):
            if el.get('phase'):
                for a in acts_k:
                    if (PHASE.search(a['name']) or [''])[0].upper() == el['phase']: el['links'].append({'uid': a['uid'], 'role': 'build', 'seq': round(i / len(els), 4)})
                if el['links']: continue
            share = None
            if len(phased) > 1:
                share = phased[min(len(phased) - 1, i * len(phased) // len(els))]
            for a in acts_k:
                if share is not None and a in phased and a is not share:
                    continue
                if share is a:
                    n = len(els); k = len(phased); p = phased.index(a)
                    lo, hi = p * n / k, (p + 1) * n / k
                    seq = (i - lo) / max(1.0, hi - lo)
                    el['links'].append({'uid': a['uid'], 'role': 'build', 'seq': round(seq, 4)})
                    continue
                lk = {'uid': a['uid'], 'role': a['role']}
                if a['role'] == 'build':
                    lk['seq'] = round(i / max(1, len(els)), 4)
                elif a['role'] == 'finish':
                    lk['state'] = a['state']
                    lk['color'] = FINISH_COLORS.get((el['category'], a['state']))
                    if a['state'] == 'painted': lk['color'] = el.get('paint_color') or (SIDING.get(el['building'], '#f0eadc') if el['category'] == 'siding' else lk['color'])
                    if el['category'] == 'balcony' and not el.get('color'): continue      # the deck stays treated wood
                el['links'].append(lk)
    by_id = {el['id']: el for el in elements}
    for el in elements:
        if el.get('host_id') in by_id and not el['links']: el['links'] = [dict(l) for l in by_id[el['host_id']]['links']]
        for c in FALLBACK.get(el['category'], ()):
            if not el['links']:
                el['links'] = [{'uid': a['uid'], 'role': 'build', 'seq': 1.0} for a in idx.get((el['building'], el['level'], c), [])]; el['link_note'] = f'no task of its own: follows {c}'
        if el['category'] in UNTIL:
            el['links'] += [{'uid': a['uid'], 'role': 'build', 'seq': 1.0} for a in acts if re.search(UNTIL[el['category']], a['name'], re.I)]
    return elements


def terrain_links(terrain, acts):
    find = lambda rx: [a['uid'] for a in acts if a['building'] == 'SITE' and re.search(rx, a['name'], re.I)]
    terrain['grading'] = [[u, f0, f1] for rx, f0, f1 in GRADING for u in find(rx)]
    terrain['lawn_activities'] = find(LAWN)


def report(elements, acts):
    linked = {lk['uid'] for el in elements for lk in el['links']}
    geo = [a for a in acts if a['task_type'] in ('construct', 'finish')]
    unmatched = [a for a in geo if a['uid'] not in linked]
    unlinked = collections.Counter((el['building'], el['level'], el['category']) for el in elements if not el['links'] and not el.get('existing'))
    return {
        'activities': len(acts),
        'by_task_type': dict(collections.Counter(a['task_type'] for a in acts).most_common()),
        'construct_or_finish': len(geo),
        'construct_or_finish_linked': len(geo) - len(unmatched),
        'construct_or_finish_unlinked': [{k: a[k] for k in ('uid', 'building', 'zone', 'floor', 'name', 'category')} for a in unmatched],
        'elements': len(elements),
        'elements_unlinked_groups': [{'building': k[0], 'level': k[1], 'category': k[2], 'count': v} for k, v in sorted(unlinked.items())],
        'unclassified_activities': sorted({a['name'] for a in acts if a['task_type'] == 'unclassified'}),
    }


def main(elements_path, sched_path, rules_path, out_dir):
    reg = json.load(open(elements_path))
    sched = json.load(open(sched_path))
    classify_activities(sched['activities'], load_rules(rules_path))
    link(reg['elements'], sched['activities'])
    terrain_links(reg['meta']['terrain'], sched['activities'])
    rep = report(reg['elements'], sched['activities'])
    json.dump(reg, open(f'{out_dir}/elements.json', 'w'))
    json.dump(sched, open(f'{out_dir}/schedule.json', 'w'), indent=1)
    json.dump(rep, open(f'{out_dir}/link_report.json', 'w'), indent=1)
    print(f"{rep['construct_or_finish_linked']} of {rep['construct_or_finish']} construct/finish activities linked; "
          f"{sum(g['count'] for g in rep['elements_unlinked_groups'])} of {rep['elements']} elements without a link")


if __name__ == '__main__':
    main(*sys.argv[1:5])
