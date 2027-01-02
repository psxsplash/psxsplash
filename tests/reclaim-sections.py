#!/usr/bin/env python3
"""Checks the pieces of the image that go to the heap while the engine runs on (src/core/reclaim.ld).

usage: reclaim-sections.py <psxsplash.elf> [tool prefix]

The engine is linked with -q, so the relocations are still there, and this finds every reference from the
rest of the engine into such a piece. Each has to be in a function of GUARDED, and that function has to ask
features::used() first, or have nothing to call it for: no terrain in the scene, no sprite system set. For the boot logo, it has to run before the logo is freed. So when this fails, add
the guard and the function's name here, or, if the two sides share what is referred to, take it out of the
piece (.shared_inline in reclaim.ld).
"""
import bisect, re, shutil, subprocess, sys

REGISTER = 'psxsplash::LuaAPI::RegisterAll('
CLEAR = 'psxsplash::SceneManager::clearScene('
TICK = 'psxsplash::SceneManager::GameTick('
LOAD = 'psxsplash::SceneManager::loadScene('
INIT = 'psxsplash::SceneManager::InitializeScene('
RENDER = ('psxsplash::Renderer::Render(', 'psxsplash::Renderer::RenderWithBVH(', 'psxsplash::Renderer::RenderWithRooms(')
GUARDED = {
    '.unused_net': (REGISTER, CLEAR, TICK, LOAD, 'psxsplash::Controls::ShieldPadPollBegin(', 'psxsplash::Controls::ShieldPadPollEnd('),
    '.unused_movie': (REGISTER, CLEAR, TICK, LOAD, 'MainScene::frame('),
    '.unused_agents': (REGISTER, TICK, INIT),
    # prepare() runs at boot, before any pack is there.
    '.unused_memcard': (REGISTER, CLEAR, 'psxsplash::SplashPackLoader::LoadSplashpack(', 'PSXSplash::prepare('),
    '.unused_music': (REGISTER, TICK, LOAD, 'psxsplash::SceneManager::serviceSong(', 'PSXSplash::prepare('),
    '.unused_cutscene': (REGISTER, TICK, INIT, CLEAR, 'psxsplash::SceneManager::cutsceneDrivesCamera('),
    '.unused_skin': (REGISTER, TICK, *RENDER, 'psxsplash::Renderer::renderSilhouette('),
    '.unused_sprites': (REGISTER, TICK, INIT, CLEAR, 'psxsplash::Renderer::endFrame(', 'psxsplash::ParticleSystem::renderOT(',
                        'psxsplash::UISystem::playAnim(', 'psxsplash::UISystem::updateAnims(',
                        'psxsplash::LuaAPI::UI_DrawTexturedTriangle(', 'psxsplash::LuaAPI::UI_PlayAnim('),
    '.unused_particles': (REGISTER, TICK, INIT, CLEAR, *RENDER, 'fireCommandTrack('),
    '.unused_terrain': (INIT, *RENDER, 'psxsplash::NavRegionSystem::getFloorY('),
    '.unused_shadows': RENDER,
    '.bootlogo': ('MainScene::frame(', 'MainScene::start('),
}


def main():
    elf = sys.argv[1]
    prefix = sys.argv[2] if len(sys.argv) > 2 else next(
        p for p in ('mipsel-none-elf-', 'mipsel-linux-gnu-') if shutil.which(p + 'nm'))
    run = lambda *a: subprocess.run([prefix + a[0], *a[1:], elf], capture_output=True, text=True, check=True).stdout
    parts = {}
    for m in re.finditer(r'^ +\d+ (\.\S+) +([0-9a-f]{8}) +([0-9a-f]+) ', run('objdump', '-h'), re.M):
        if m[1] in GUARDED and int(m[2], 16):
            start = int(m[3], 16) & 0xffffffff
            parts[m[1]] = (start, start + int(m[2], 16))
    part_of = lambda a: next((n for n, (lo, hi) in parts.items() if lo <= a < hi), None)
    syms = []
    for line in run('nm', '-nC').splitlines():
        f = line.split(None, 2)
        if len(f) == 3 and f[1] not in 'AaNU' and not f[2].startswith(('$L', '__')):
            syms.append((int(f[0], 16) & 0xffffffff, f[2]))
    addresses = [s[0] for s in syms]

    def holder(a):
        i = bisect.bisect_right(addresses, a) - 1
        return syms[i][1] if i >= 0 else '?'

    def word(a):
        dump = run('objdump', '-s', '--start-address=%#x' % a, '--stop-address=%#x' % (a + 4))
        m = re.search(r'^ %x ([0-9a-f]{8})' % a, dump, re.M)
        return int.from_bytes(bytes.fromhex(m[1]), 'little')

    bad, seen = set(), {p: set() for p in parts}
    table = re.compile(r'^([0-9a-f]{8})\s+[0-9a-f]{8}\s+(R_MIPS_\S+)\s+([0-9a-f]{8})\s+(\S+)')
    for m in filter(None, map(table.match, run('readelf', '-rW').splitlines())):
        at, to = int(m[1], 16), int(m[3], 16)
        part = part_of(to)
        # Debug information has relocations too, at offsets that are no addresses.
        if not part or part_of(at) == part or not 0x80000000 <= at < 0x80800000: continue
        if m[4].startswith(('__unused_', '__boot_logo_')): continue
        # Constructors run before everything else. A word in a table is one's address, or it is a finding.
        who = holder(at)
        if m[2] == 'R_MIPS_32': who = '%s, in the word at %#x' % (holder(word(at)), at)
        if who.startswith(('_GLOBAL__sub_I_', 'global constructors')): continue
        ok = next((g for g in GUARDED[part] if g in who), None)
        if ok: seen[part].add(ok)
        else: bad.add('%s is used by %s' % (part, who))
    for part, (lo, hi) in parts.items():
        print('%s: %d bytes, used by %d functions' % (part, hi - lo, len(seen[part])))
        if not seen[part]: bad.add('nothing uses %s: is the engine linked with -q?' % part)
    if not parts: bad.add('no piece of reclaim.ld is in there')
    for b in sorted(bad): print('fail: ' + b)
    sys.exit(bool(bad))


main()
