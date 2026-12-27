"""bundle.py PROGRAM APP : copies the Homebrew libraries PROGRAM needs into APP/Contents/Frameworks and points everything there"""
import subprocess, sys, os, shutil
prog, app = sys.argv[1:3]; fw = f'{app}/Contents/Frameworks'; os.makedirs(fw, exist_ok=True); done = {}
def run(*a): return subprocess.run(a, check=True, capture_output=True, text=True).stdout
def deps(f, own=None):
    for l in run('otool', '-L', f).splitlines()[1:]:
        p = l.split()[0]
        if not p.startswith(('/usr/lib', '/System')) and os.path.basename(p) != own: yield p
def bring(p, near):
    n = os.path.basename(p)
    if n not in done:
        src = next((os.path.realpath(q) for q in (p, os.path.join(near, n), '/opt/homebrew/lib/'+n) if os.path.isabs(q) and os.path.exists(q)), None)
        if not src: sys.exit(f'{n} not found')
        done[n] = f'{fw}/{n}'; shutil.copyfile(src, done[n]); os.chmod(done[n], 0o755); fix(done[n], os.path.dirname(src), n)
        run('install_name_tool', '-id', '@rpath/'+n, done[n]); run('codesign', '-f', '-s', '-', done[n])
    return n
def fix(f, near, own=None):
    for p in list(deps(f, own)):
        n = bring(p, near); to = ('@loader_path/' if own else '@executable_path/../Frameworks/')+n
        if p != to: run('install_name_tool', '-change', p, to, f)
fix(prog, '/opt/homebrew/lib'); print(len(done), 'libraries')
