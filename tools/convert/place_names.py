"""Retain raw exterior names so enabled CELLs define labels and their centroids."""
import base64

from mwfiles import Record


def build_place_names(db, header_history):
    rows = []
    for xy, record in sorted((xy, rec) for xy, rec in db['CELL'].items() if isinstance(xy, tuple)):
        versions = header_history.get(xy)
        if versions:
            names = [{'source': version['source'], 'name': Record('CELL', version['flags'],
                      [(tag, base64.b64decode(data)) for tag, data in version['subs']]).id or ''}
                     for version in versions]
        else:
            names = [{'source': '', 'name': record.id or ''}]
        if not any(version['name'] for version in names):
            continue
        if len(names) > 1024 or any(len(v['name'].encode('utf-8')) > 1024 for v in names):
            raise ValueError(f'Too many or oversized exterior names at {xy}')
        rows.append({'grid': list(xy), 'versions': names})
    if len(rows) > 65536:
        raise ValueError('Too many named exterior cells')
    return {'place_names_version': 1, 'map_places_count': len(rows), 'map_places': rows}
