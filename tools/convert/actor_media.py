"""Reachable source-owned NIF choices for one selected NPC or creature record."""
import hashlib
import itertools


def build_actor_media(archive, actor_id, record_version, convert, suffixes=('.nif', '.kf'), max_assets=64):
    """convert(choices, key) -> (library/skeleton/scale metadata, NIF dependencies).

    Discover fallback paths as choices change, then package every reachable
    selection. Libraries use content keys; skeleton indices belong to the same
    selected archive view as their meshes.
    """
    baseline, dependencies = convert({}, None)
    paths = {path for path in dependencies if path.endswith(suffixes)}
    converted = {}
    for attempt in range(12):
        chains = []
        for path in sorted(paths):
            versions = archive.versions(path)
            start = next((i for i in range(len(versions) - 1, -1, -1)
                          if '' in versions[i].sources), 0)
            versions = versions[start:]
            if not versions or not any('' not in version.sources for version in versions):
                continue
            hashes = {hashlib.sha256(version.read()).digest() for version in versions}
            if '' not in versions[0].sources:
                hashes.add(None)
            if len(hashes) > 1:
                chains.append((path, versions))
        if not chains:
            return None
        if len(chains) > max_assets:
            raise ValueError(f'Too many actor dependencies for {actor_id}: {len(chains)} (limit {max_assets})')
        sources = sorted({source for _, chain in chains for version in chain
                          for source in version.sources if source})
        if len(sources) > 10:
            raise ValueError(f'Too many actor mesh sources for {actor_id}')
        selections = dict.fromkeys(tuple(next((i for i in range(len(chain) - 1, -1, -1)
                                  if chain[i].active(disabled)), -1) for _, chain in chains)
                    for bits in itertools.product((False, True), repeat=len(sources))
                    for disabled in ({source for source, off in zip(sources, bits) if off},))
        profiles = []
        discovered = set(paths)
        for versions in selections:
            latest = all(index == len(chain) - 1 for index, (_, chain) in zip(versions, chains))
            if latest:
                media = baseline
            else:
                choices = {path: chain[index] if index >= 0 else None
                           for (path, chain), index in zip(chains, versions)}
                content = tuple((path, hashlib.sha256(version.read()).hexdigest() if version else None)
                                for path, version in choices.items())
                if content not in converted:
                    key = 'asset_' + hashlib.sha256(repr((actor_id, record_version, content)).encode()).hexdigest()[:24]
                    converted[content] = convert(choices, key)
                media, deps = converted[content]
                discovered.update(path for path in deps if path.endswith(suffixes))
            profiles.append({'versions': versions, **media})
        if discovered == paths:
            return {'id': actor_id, 'version': record_version,
                    'assets': [{'id': path, 'versions': [{'sources': version.sources} for version in chain]}
                               for path, chain in chains], 'profiles': profiles}
        paths = discovered
    raise ValueError(f'Actor mesh dependency discovery did not settle for {actor_id}')
