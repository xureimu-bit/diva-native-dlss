"""Exercise the packaged Windows installer against disposable game directories only."""
from pathlib import Path
from tempfile import TemporaryDirectory
from zipfile import ZipFile
from subprocess import run
import argparse, json, tomllib

cli = argparse.ArgumentParser()
cli.add_argument('package', type=Path)
cli.add_argument('previous', type=Path)
args = cli.parse_args()
panel = Path('mods/Diva Mod Panels')
renderer = Path('mods/Diva Native DLSS')
physics = Path('mods/Diva Physics Timing')


def invoke(folder, *flags, error=None):
    p = run(['powershell.exe','-NonInteractive','-NoProfile','-ExecutionPolicy','Bypass','-File',
             str(args.package.resolve()/'Install.ps1'), '-GamePath', str(folder), '-GuiOutput', *flags],
            capture_output=True, encoding='utf8', errors='replace', timeout=30)
    events = [json.loads(line[9:]) for line in p.stdout.splitlines() if line.startswith('DIVA_GUI ')]
    assert events and ((p.returncode == 0) == (error is None)), (p.stdout[-500:], p.stderr[-500:])
    if error:
        assert events[-1]['Data']['Reason'] == error, events
    return events


def fixture(path):
    path.mkdir()
    for f in ('dinput8.dll', 'DivaMegaMix.exe', 'nvngx_dlss.dll'):
        (path/f).write_bytes(b'test')
    with ZipFile(args.previous) as z:
        for name in z.namelist():
            if name.startswith('payload/mods/'):
                dest = path/name[8:]
                dest.parent.mkdir(exist_ok=True, parents=True)
                dest.write_bytes(z.read(name))
    (path/'config.toml').write_bytes(b'enabled = true\r\nmods = "mods"\r\npriority = ["Diva Native DLSS", "Diva Physics Timing"]\r\n[other]\r\npriority = ["keep"]\r\n')
    (path/panel/'DivaModPanels.log').write_bytes(b'[game 1] settings prewarmed 2\r\n')
    (path/panel/'personal.txt').write_bytes(b'keep')
    (path/renderer/'color.ini').write_bytes(b'[Color]\r\nEnabled=1\r\nExposure=-10\r\n')
    (path/physics/'physics.ini').write_bytes(b'[Physics]\r\nHairHz=37\r\n')
    (path/renderer/'settings.ini').write_bytes(b'[DLSS]\r\nDebugMotion=0\r\nShortcutMode=2\r\n')
    return path


def status(folder):
    return invoke(folder,'-CheckStatus')[-1]['Data']


def snapshot(path):
    return {f.relative_to(path):f.read_bytes() for f in path.rglob('*') if f.is_file()}


def test(root):
    repair = ['-Components','Panels','-RepairPanels']
    g = fixture(root/'disabled')
    cfg = g/panel/'config.toml'
    cfg.write_bytes(cfg.read_bytes().replace(b'enabled = true',b'enabled = false'))
    disabled = cfg.read_bytes()
    before = snapshot(g)
    assert status(g)['PanelConfig'] == 'disabled'
    changes = invoke(g,'-Components','Both')
    assert 'panel_disabled' in [m['Code'] for m in changes]
    assert cfg.read_bytes() == disabled and 'Diva Mod Panels' not in tomllib.loads((g/'config.toml').read_text())['priority']
    assert all((g/name).read_bytes()==data for name,data in before.items() if name.suffix in ('.ini','.log') or name.name=='personal.txt')
    invoke(g,*repair)
    assert status(g)['PanelConfig']=='enabled'
    assert status(g)['PanelSession']=='not_running'
    assert any(f.read_bytes()==disabled for f in cfg.parent.glob('config.toml.before-diva-setup-*.bak'))
    loader=tomllib.loads((g/'config.toml').read_text())
    assert loader['priority'].count('Diva Mod Panels') == 1 and loader['other']['priority'] == ['keep']
    fixed=snapshot(g)
    invoke(g,*repair)
    assert fixed==snapshot(g)
    print('PASS disabled -> normal update preserves disabled -> explicit repair with backup, priority, idempotence', flush=True)
    g = fixture(root/'bad-ui')
    invoke(g,'-Components','Panels')
    assert status(g)['PanelFiles']=='present'
    bad=g/panel/'ui/panel.js'
    bad.write_bytes(b'custom javascript')
    assert status(g)['PanelFiles']=='different'
    invoke(g,'-Components','Panels',error='different_version')
    missing=g/panel/'Diva Mod Settings.exe'
    missing.unlink()
    assert status(g)['PanelFiles']=='incomplete'
    before=snapshot(g)
    invoke(g,*repair)
    assert missing.exists() and status(g)['PanelFiles']=='present'
    assert any(f.read_bytes()==b'custom javascript' for f in bad.parent.glob('panel.js.before-diva-setup-*.bak'))
    assert all((g/name).read_bytes()==data for name,data in before.items() if not name.is_relative_to(panel) and name!=Path('config.toml'))
    print('PASS missing EXE and corrupted UI recovered without touching cores or settings', flush=True)
    g = fixture(root/'old-dll')
    cfg=g/panel/'config.toml'
    cfg.write_bytes(cfg.read_bytes().replace(b'DivaModPanels.dll',b'old.dll'))
    assert status(g)['PanelConfig']=='invalid'
    invoke(g,*repair)
    assert status(g)['PanelConfig']=='enabled'
    cfg.write_bytes(cfg.read_bytes()+b'\r\n[profile]\r\nenabled = false\r\n')
    (g/'config.toml').write_bytes(b'enabled = true\r\n[other]\r\npriority = ["other"]\r\n')
    before=snapshot(g)
    invoke(g,*repair)
    assert before==snapshot(g) and status(g)['PanelConfig']=='enabled'
    print('PASS incorrect DLL repaired, custom fields and CRLF section protected',flush=True)
    g=fixture(root/'old')
    assert status(g)['PanelConfig']=='unlisted'
    detected = invoke(g,'-Inspect')[-1]['Data']
    assert detected['DlaaBinary'] in ('upgrade','same') and detected['PanelBinary'] in ('upgrade','same')
    invoke(g,'-Components','Both')
    state=status(g)
    assert state['PanelFiles']=='present' and state['PanelConfig']=='enabled',state
    invoke(g,'-Components','Both','-RepairPanels',error='bad_repair')
    print('PASS enabled old panel upgraded, invalid repair scope blocked',flush=True)
    core = g/renderer/'DivaNativeDLSS.dll'
    core.write_bytes(b'unknown version')
    before=snapshot(g)
    assert invoke(g,'-Inspect')[-1]['Data']['DlaaBinary']=='unknown'
    invoke(g,'-Components','Both',error='different_version')
    assert before==snapshot(g)
    print('PASS unknown core left untouched',flush=True)
    g=fixture(root/'rollback')
    cfg=g/panel/'config.toml'
    cfg.write_bytes(cfg.read_bytes().replace(b'enabled = true',b'enabled = false'))
    (g/panel/'ui/panel.js').write_bytes(b'old content')
    before=snapshot(g)
    # The loader priority change is last in the transaction. Simulate a file in use.
    with (g/'config.toml').open('rb'):
        events=invoke(g,*repair,error='unexpected')
    assert 'copy' in [m['Code'] for m in events]
    assert not events[-1]['Data']['RollbackFailed'] and before==snapshot(g)
    print('PASS locked loader config rolls back the earlier panel repairs',flush=True)


with TemporaryDirectory(prefix='panel-repair-') as folder:
    test(Path(folder))
