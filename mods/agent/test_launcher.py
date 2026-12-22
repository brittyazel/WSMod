"""test_launcher.py - run the game once against a local Bezgelor server, as an automated test (mods/agent/README.md).
Usage: python3 -I mods/agent/test_launcher.py [--config FILE] [--keep]

Reads test_launcher.ini (next to this script unless --config names another; test_launcher.example.ini shows every
key), then:
  1. checks agent.dll (mods/agent, built with WSMod: meson compile -C buildDir) and reads WSMod's version from the
     version.dll the run uses (the client's own unless [client] wsmod_dll names another);
  2. makes the run's folder, <output_dir>/<date>_<time>/, and in it client/: a client view, laid out as the install
     is. client/ has a link to each entry of the install's folder (the one holding Client64, with Patch/ in it), an
     empty Errors/ of its own, and Client64/: a link to each of the client folder's files and folders but
     version.dll, wsmod/ and the *.log files, a copy of WSMod's version.dll, and a fresh wsmod/ with agent.dll (and
     DXVK's d3d11.dll and dxgi.dll, if [client] dxvk names them) in mods/, the run's settings.ini (the custom server pointed at the local server, url_mapper and the performance and
     graphics features off, and any sections [wsmod] settings adds) and its diagnostics.ini (if [wsmod] diagnostics
     names one). The game runs from the view, so nothing is written into the install, and the client's own wsmod/
     (its settings, its mods) is never read;
  3. under Wine, gives the run the tests' own Wine prefix ([client] wine_prefix), a fresh copy of it in the run's
     folder unless [client] fresh_prefix = no, so the game's own settings in the prefix start the same every run
     and the player's prefix is never used;
  4. starts the server, if [server] start is set, and waits until the start command has finished (it returns once the
     server is ready) and the server's ports take connections;
  5. makes a throwaway account (random name and password) with [server] create_account;
  6. starts the game from the view with the account in WSMOD_TEST_ACCOUNT and WSMOD_TEST_PASSWORD (and the realm and
     character in WSMOD_TEST_REALM and WSMOD_TEST_CHARACTER; under Wine, with version=n,b in WINEDLLOVERRIDES, so the
     game loads WSMod and not Wine's own version.dll), and ends it if it runs past [run] time_limit_seconds;
  7. reads the agent's stages and the connections it refused from wsmod.log, stops the server it started and the Wine
     prefix's processes, removes the view's links and the prefix copy (keeping the files the run made), writes
     summary.json and says how the run went.
Exits 0 if the run passed, 1 if it did not, 2 if it could not be run at all.

WSMod itself has no testing code: everything that happens inside the game is the agent's (a mod), and everything
else is this script's. The account is never written to a file or printed. The server's own commands see it
(create_account gets it as arguments), which is why it must be a throwaway account on a throwaway server."""

# SPDX-License-Identifier: MIT
# Part of WSMod. See the LICENSE file in the repository root.

import argparse
import configparser
import datetime
import json
import os
import re
import secrets
import shlex
import shutil
import signal
import socket
import subprocess
import sys
import time

# the folder this script is in, where test_launcher.ini is looked for by default
HERE = os.path.dirname(os.path.abspath(__file__))
# the repository, which relative paths in test_launcher.ini start from
ROOT = os.path.dirname(os.path.dirname(HERE))
# what the agent DLL holds, with its version (mods/agent/src/agent.c)
AGENT_MARK = re.compile(rb'wsmod-agent ([0-9A-Za-z.+-]+)\x00')
# the first line of the settings.ini a WSMod version.dll writes, which holds its version (src/core/settings.c)
WSMOD_MARK = re.compile(rb'# WSMod ([0-9A-Za-z.+-]+) settings\n')
# the agent's lines in wsmod.log: it was loaded; a stage; a connection its guard refused
AGENT_LOADED = 'agent: version '
STAGE_LINE = re.compile(r'agent: stage ([a-z_]+)(?:: (.*?))?(?:; ending the game)?$', re.MULTILINE)
REFUSED_LINE = re.compile(r'agent: guard: refused a connection to (.+?) \(')
# a feature WSMod ran (src/startup.c logs "feature: <name>", with more after it when it skipped one)
FEATURE_RAN = re.compile(r'feature: ([a-z0-9_]+)$', re.MULTILINE)
# the features a run turns off unless [wsmod] features_off says otherwise: those of src/performance/registry.c and
# src/graphics/registry.c, so a run sees the game as it is (summary.json lists every feature that did run, which shows
# when this list falls behind)
FEATURES_OFF = ('job_workers', 'parallel_draws', 'parallel_poses', 'occlusion_cull', 'parallel_sorts', 'job_signals',
                'texture_jobs', 'ssao', 'shadows', 'terrain_fine_detail')
# the client folder's entries the view leaves out, besides every *.log (WSMod's, and DXVK's WildStar64_d3d11.log and
# the like, which a link would have the run write into the install's): the view has its own (case does not matter on
# Windows)
LEFT_OUT = {'version.dll', 'wsmod'}
# the install folder's entries the view makes as empty folders of its own instead of linking them, because the game
# writes into them (Errors/: its crash reports)
MADE_FRESH = {'errors'}
# the agent's file name, in the build and in the view's wsmod/mods/
AGENT_NAME = 'agent.dll'
# DXVK's two DLLs, which WSMod loads from wsmod/mods when both are there (src/platform/game/dxvk_load.c)
DXVK_FILES = ('d3d11.dll', 'dxgi.dll')
# how long a server's stop command, or a Wine prefix's processes, may take to end, in seconds
STOP_SECONDS = 60


class LauncherError(Exception):
    """A problem that stops the run before it can say anything about the game."""


def read_config(path):
    """Reads test_launcher.ini.

    Args:
        path: The file.
    Returns:
        A dict of the settings, with defaults filled in and paths made absolute.
    Raises:
        LauncherError: The file is missing, or a key is missing or bad.
    """
    parser = configparser.ConfigParser(interpolation=None, inline_comment_prefixes=(';', '#'))
    if not parser.read(path):
        raise LauncherError(f'cannot read {path} (copy test_launcher.example.ini next to it and fill it in)')

    def get(section, key, fallback=None):
        """Reads a key, stripped; the fallback if it is missing or empty; a LauncherError if required and missing."""
        value = parser.get(section, key, fallback='').strip()
        if value:
            return value
        if fallback is None:
            raise LauncherError(f'{path}: [{section}] {key} is required')
        return fallback

    def path_value(section, key, fallback=None):
        """Reads a key as a path, relative ones starting from the repository."""
        value = get(section, key, fallback)
        return os.path.normpath(os.path.join(ROOT, os.path.expanduser(value))) if value else value

    def number(section, key, fallback):
        """Reads a key as a whole number of at least 1."""
        text = get(section, key, str(fallback))
        if not text.isdigit() or int(text) < 1:
            raise LauncherError(f'{path}: [{section}] {key} must be a whole number of at least 1: {text}')
        return int(text)

    def word_list(section, key, fallback):
        """Reads a key as words separated by commas."""
        return [word.strip() for word in get(section, key, fallback).split(',') if word.strip()]

    try:
        ports = [int(port) for port in word_list('server', 'ports', '6600, 23115, 24000')]
    except ValueError:
        raise LauncherError(f'{path}: [server] ports must be numbers separated by commas') from None
    fresh_text = get('client', 'fresh_prefix', 'yes').lower()
    if fresh_text not in ('yes', 'no'):
        raise LauncherError(f'{path}: [client] fresh_prefix must be yes or no: {fresh_text}')

    client_folder = path_value('client', 'folder')
    config = {
        'client_folder': client_folder,
        'exe': get('client', 'exe', 'WildStar64.exe'),
        'launch': get('client', 'launch', ''),
        'wine_prefix': path_value('client', 'wine_prefix', ''),
        'fresh_prefix': fresh_text == 'yes',
        'wineserver': get('client', 'wineserver', 'wineserver'),
        'wsmod_dll': path_value('client', 'wsmod_dll', os.path.join(client_folder, 'version.dll')),
        'dxvk': path_value('client', 'dxvk', ''),
        'agent': path_value('client', 'agent', os.path.join('buildDir', 'mods', 'agent', AGENT_NAME)),
        'extra_settings': path_value('wsmod', 'settings', ''),
        'diagnostics': path_value('wsmod', 'diagnostics', ''),
        'features_off': word_list('wsmod', 'features_off', ', '.join(FEATURES_OFF)),
        'bezgelor': path_value('server', 'bezgelor', ''),
        'start': get('server', 'start', ''),
        'stop': get('server', 'stop', ''),
        'create_account': get('server', 'create_account'),
        'host': get('server', 'host', '127.0.0.1'),
        'ports': ports,
        'ready_seconds': number('server', 'ready_seconds', 300),
        'output_dir': path_value('run', 'output_dir'),
        'time_limit_seconds': number('run', 'time_limit_seconds', 300),
        'realm': get('run', 'realm', ''),
        'character': get('run', 'character', ''),
    }
    if not os.path.isfile(os.path.join(config['client_folder'], config['exe'])):
        raise LauncherError(f"no {config['exe']} in [client] folder {config['client_folder']}")
    if config['bezgelor'] and not os.path.isdir(config['bezgelor']):
        raise LauncherError(f"[server] bezgelor is not a folder: {config['bezgelor']}")
    for key, name in (('extra_settings', '[wsmod] settings'), ('diagnostics', '[wsmod] diagnostics')):
        if config[key] and not os.path.isfile(config[key]):
            raise LauncherError(f'{name} is not a file: {config[key]}')
    for name in DXVK_FILES if config['dxvk'] else ():
        if not os.path.isfile(os.path.join(config['dxvk'], name)):
            raise LauncherError(f"[client] dxvk {config['dxvk']} has no {name} (it is DXVK's 64-bit folder, x64/)")
    if uses_wine(config):
        if not config['wine_prefix']:
            raise LauncherError(f'{path}: [client] wine_prefix is required with a wine launch: the tests have a prefix '
                                f'of their own, never the one you play in')
        players = {os.path.realpath(os.path.expanduser('~/.wine'))}
        if os.environ.get('WINEPREFIX'):
            players.add(os.path.realpath(os.environ['WINEPREFIX']))
        if os.path.realpath(config['wine_prefix']) in players:
            raise LauncherError(f"[client] wine_prefix {config['wine_prefix']} is the prefix you play in (~/.wine or "
                                f'your WINEPREFIX): give the tests one of their own')
    return config


def uses_wine(config):
    """Tells whether the game is started with Wine (the launch command's first word is wine or wine64).

    Args:
        config: The launcher's settings.
    Returns:
        True if it is.
    """
    words = shlex.split(config['launch'])
    return bool(words) and os.path.basename(words[0]) in ('wine', 'wine64')


def read_mark(path, mark, what):
    """Reads the version a DLL carries in a known piece of text.

    Args:
        path: The DLL.
        mark: The pattern, whose first group is the version.
        what: What the DLL should be, for the message.
    Returns:
        The version.
    Raises:
        LauncherError: The file cannot be read or does not hold the mark.
    """
    try:
        with open(path, 'rb') as dll:
            found = mark.search(dll.read())
    except OSError as error:
        raise LauncherError(f'cannot read {path}: {error}') from None
    if not found:
        raise LauncherError(f'{path} is not {what}')
    return found.group(1).decode()


def make_run_folder(output_dir):
    """Makes the run's folder, named by the local time, with -2, -3, ... added if that is taken.

    Args:
        output_dir: The folder runs go in; made if missing.
    Returns:
        The run's folder.
    """
    os.makedirs(output_dir, exist_ok=True)
    stamp = datetime.datetime.now().strftime('%Y-%m-%d_%H-%M-%S')
    attempt = 1
    while True:
        name = stamp if attempt == 1 else f'{stamp}-{attempt}'
        folder = os.path.join(output_dir, name)
        try:
            os.mkdir(folder)
            return folder
        except FileExistsError:
            attempt += 1


def settings_ini(config, version):
    """Writes the text of the run's wsmod/settings.ini: the custom server pointed at the local server, url_mapper off
    (its rules point at bezgelor.com, which the agent's guard would refuse), the features in [wsmod] features_off off,
    then the sections [wsmod] settings adds. It starts with WSMod's version, so WSMod takes it as its own.

    Args:
        config: The launcher's settings.
        version: The version of the WSMod the run uses.
    Returns:
        The text.
    """
    host = config['host']
    lines = [
        f'# WSMod {version} settings',
        '# Written by mods/agent/test_launcher.py for one run; see mods/agent/README.md.',
        '[custom_server]',
        f'auth = {host}',
        f'auth_nc = {host}',
        f'patcher = {host}',
        '[url_mapper]',
        'enabled = no',
    ]
    for feature in config['features_off']:
        lines += [f'[{feature}]', 'enabled = no']
    text = '\n'.join(lines) + '\n'
    if config['extra_settings']:
        with open(config['extra_settings'], encoding='utf-8') as extra:
            text += f"# from {os.path.basename(config['extra_settings'])}\n" + extra.read()
    return text


def diagnostics_ini(config, version):
    """Writes the text of the run's wsmod/diagnostics.ini from [wsmod] diagnostics, starting with WSMod's version.

    Args:
        config: The launcher's settings.
        version: The version of the WSMod the run uses.
    Returns:
        The text, or None if [wsmod] diagnostics is not set (WSMod then makes one with its defaults).
    """
    if not config['diagnostics']:
        return None
    with open(config['diagnostics'], encoding='utf-8') as diagnostics:
        lines = diagnostics.read().splitlines()
    if lines and lines[0].startswith('# WSMod '):
        lines = lines[1:]  # a version line of its own is replaced by the run's WSMod's
    return f'# WSMod {version} diagnostics\n' + '\n'.join(lines) + '\n'


def link_entries(source, destination, skip):
    """Makes a link in a folder to each entry of another, but those `skip` says to leave out.

    Args:
        source: The folder whose entries are linked.
        destination: The folder the links go in.
        skip: Called with an entry's name; True leaves it out.
    Returns:
        How many links were made.
    """
    links = 0
    for entry in sorted(os.scandir(source), key=lambda found: found.name):
        if skip(entry.name):
            continue
        os.symlink(entry.path, os.path.join(destination, entry.name), target_is_directory=entry.is_dir())
        links += 1
    return links


def make_view(config, view, version):
    """Makes the client view, laid out as the install is: in `view`, a link to each entry of the install's folder (the
    client folder's parent) but the client folder and those in MADE_FRESH, which are empty folders of its own; in
    the view's client folder, a link to each of the client folder's entries but those in LEFT_OUT and the *.log
    files, a copy of WSMod's version.dll, and a fresh wsmod/ holding agent.dll in mods/, settings.ini and, if asked
    for, diagnostics.ini.

    Args:
        config: The launcher's settings.
        view: The view's folder (it must not exist yet).
        version: The version of the WSMod the run uses.
    Returns:
        (the view's client folder, where the game runs; how many links were made).
    """
    client_name = os.path.basename(config['client_folder'])
    install_folder = os.path.dirname(config['client_folder'])
    game_folder = os.path.join(view, client_name)
    os.mkdir(view)
    os.mkdir(game_folder)
    for name in os.listdir(install_folder):
        if name.lower() in MADE_FRESH:
            os.mkdir(os.path.join(view, name))
    links = link_entries(install_folder, view, lambda name: name == client_name or name.lower() in MADE_FRESH)
    links += link_entries(config['client_folder'], game_folder,
                          lambda name: name.lower() in LEFT_OUT or name.lower().endswith('.log'))

    shutil.copyfile(config['wsmod_dll'], os.path.join(game_folder, 'version.dll'))
    wsmod = os.path.join(game_folder, 'wsmod')
    os.makedirs(os.path.join(wsmod, 'mods'))
    shutil.copyfile(config['agent'], os.path.join(wsmod, 'mods', AGENT_NAME))
    # the tests' Wine prefix has no DXVK of its own: WSMod loads it from wsmod/mods instead
    for name in DXVK_FILES if config['dxvk'] else ():
        shutil.copyfile(os.path.join(config['dxvk'], name), os.path.join(wsmod, 'mods', name))
    files = {'settings.ini': settings_ini(config, version), 'diagnostics.ini': diagnostics_ini(config, version)}
    for name, text in files.items():
        if text is not None:
            with open(os.path.join(wsmod, name), 'w', newline='\r\n') as ini:
                ini.write(text)
    return game_folder, links


def remove_links(view, game_folder):
    """Removes the view's links (never what they point at), in both its folders, keeping the files the run made.

    Args:
        view: The view's folder.
        game_folder: The view's client folder.
    Returns:
        How many links were removed.
    """
    removed = 0
    for folder in (view, game_folder):
        if not os.path.isdir(folder):
            continue
        for entry in os.scandir(folder):
            if entry.is_symlink():
                os.unlink(entry.path)
                removed += 1
    return removed


def prepare_prefix(config, run_folder):
    """Picks the Wine prefix the run uses: the tests' own ([client] wine_prefix), made with wineboot if it is missing,
    and copied into the run's folder unless fresh_prefix = no.

    Args:
        config: The launcher's settings.
        run_folder: The run's folder.
    Returns:
        The prefix the game runs in, or None if the game is not started with Wine.
    Raises:
        LauncherError: The prefix cannot be made or copied.
    """
    if not uses_wine(config):
        return None
    template = config['wine_prefix']
    if not os.path.isdir(template):
        print(f"prefix: making the tests' prefix {template} (once; this takes a while)")
        made = subprocess.run(shlex.split(config['launch']) + ['wineboot', '--init'],
                              env=dict(os.environ, WINEPREFIX=template), stdin=subprocess.DEVNULL,
                              stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False)
        stop_prefix(config, template)
        if made.returncode != 0 or not os.path.isdir(template):
            raise LauncherError(f'wineboot could not make the prefix {template}')
    if not config['fresh_prefix']:
        print(f'prefix: {template} (kept between runs)')
        return template
    prefix = os.path.join(run_folder, 'wineprefix')
    copied = subprocess.run(['cp', '-a', '--reflink=auto', template, prefix], stdin=subprocess.DEVNULL, check=False)
    if copied.returncode != 0:
        raise LauncherError(f"cannot copy the prefix {template} into the run's folder")
    print(f'prefix: a fresh copy of {template}')
    return prefix


def stop_prefix(config, prefix):
    """Ends every process still running in a Wine prefix (its wineserver, and what the game left), and waits for it.
    Only ever called on the tests' own prefix.

    Args:
        config: The launcher's settings.
        prefix: The prefix, or None.
    """
    if prefix is None:
        return
    environment = dict(os.environ, WINEPREFIX=prefix)
    for flag in ('-k', '-w'):
        subprocess.run([config['wineserver'], flag], env=environment, stdin=subprocess.DEVNULL,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=STOP_SECONDS, check=False)


def command(config, text, **values):
    """Splits a command from test_launcher.ini into its words, putting values in its {placeholders}: in every command
    {repo} (this repository, such as for mods/agent/bezgelor_podman.sh) and {bezgelor} ([server] bezgelor), and the
    ones a command is given.

    Args:
        config: The launcher's settings.
        text: The command, as written (shell quoting allowed; no shell runs it).
        **values: The placeholders' values.
    Returns:
        The words.
    """
    values = dict(values, repo=ROOT, bezgelor=config['bezgelor'])
    return [word.format(**values) for word in shlex.split(text)]


def ports_ready(host, ports):
    """Tells whether every port takes a connection now.

    Args:
        host: The server's address.
        ports: The ports.
    Returns:
        True if all of them do.
    """
    for port in ports:
        try:
            with socket.create_connection((host, port), timeout=1):
                pass
        except OSError:
            return False
    return True


def start_server(config, run_folder):
    """Starts the server with [server] start, if set, and waits until it is ready. The start command says when by
    exiting 0 (an error code fails the run): a port that takes connections proves nothing behind rootless podman,
    whose port forwarding answers before the server behind it listens. Then, and with no start command (a server
    already running), the ports must take connections. If the server does not come up, what was started is stopped.

    Args:
        config: The launcher's settings.
        run_folder: The run's folder, where server.log goes.
    Returns:
        The start command's process, or None if no start command is set.
    Raises:
        LauncherError: The start command failed or did not finish in time, or the ports were not ready in time.
    """
    server = None
    deadline = time.monotonic() + config['ready_seconds']
    if config['start']:
        with open(os.path.join(run_folder, 'server.log'), 'wb') as log:
            server = subprocess.Popen(command(config, config['start']), cwd=config['bezgelor'] or None, stdout=log,
                                      stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, start_new_session=True)
        print(f"server: starting ({config['start']}), output in server.log")
        try:
            exit_code = server.wait(timeout=config['ready_seconds'])
        except subprocess.TimeoutExpired:
            stop_server(config, server)
            raise LauncherError(f"the start command did not finish within {config['ready_seconds']} s "
                                f'(see server.log)') from None
        if exit_code != 0:
            stop_server(config, server)
            raise LauncherError(f'the start command exited with code {exit_code} (see server.log)')
    while not ports_ready(config['host'], config['ports']):
        if time.monotonic() > deadline:
            stop_server(config, server)
            raise LauncherError(f"the server's ports {config['ports']} on {config['host']} were not ready within "
                                f"{config['ready_seconds']} s")
        time.sleep(1)
    print(f"server: ports {', '.join(map(str, config['ports']))} on {config['host']} take connections")
    return server


def stop_server(config, server):
    """Stops the server the launcher started: with [server] stop if set, then by ending the start command's process
    group if it is still running.

    Args:
        config: The launcher's settings.
        server: The process start_server returned, or None.
    """
    if server is None:
        return
    if config['stop']:
        subprocess.run(command(config, config['stop']), cwd=config['bezgelor'] or None, stdin=subprocess.DEVNULL,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=STOP_SECONDS, check=False)
    if server.poll() is None:
        os.killpg(server.pid, signal.SIGTERM)
        try:
            server.wait(timeout=STOP_SECONDS)
        except subprocess.TimeoutExpired:
            os.killpg(server.pid, signal.SIGKILL)
            server.wait()
    print('server: stopped')


def make_account(config, run_folder):
    """Makes a throwaway account with [server] create_account: a random email address and password.

    Args:
        config: The launcher's settings.
        run_folder: The run's folder, where account.log (the command's output) goes.
    Returns:
        (email, password).
    Raises:
        LauncherError: The command failed.
    """
    email = f'wsmod-test-{secrets.token_hex(6)}@example.com'
    password = secrets.token_urlsafe(24)
    with open(os.path.join(run_folder, 'account.log'), 'wb') as log:
        result = subprocess.run(command(config, config['create_account'], email=email, password=password),
                                cwd=config['bezgelor'] or None, stdout=log, stderr=subprocess.STDOUT,
                                stdin=subprocess.DEVNULL, check=False)
    if result.returncode != 0:
        raise LauncherError(f'create_account exited with code {result.returncode} (see account.log)')
    print(f'account: made {email}')
    return email, password


def run_game(config, game_folder, run_folder, prefix, email, password):
    """Starts the game from the view with the account (and the realm and character) in its environment, and waits for
    it to end, ending it when the time limit runs out.

    Args:
        config: The launcher's settings.
        game_folder: The view's client folder.
        run_folder: The run's folder, where game.log (the launch command's own output) goes.
        prefix: The Wine prefix to run in, or None.
        email: The account's name.
        password: The account's password.
    Returns:
        (exit code, True if the time limit ran out).
    """
    environment = dict(os.environ, WSMOD_TEST_ACCOUNT=email, WSMOD_TEST_PASSWORD=password,
                       WSMOD_TEST_REALM=config['realm'], WSMOD_TEST_CHARACTER=config['character'])
    if prefix:
        environment['WINEPREFIX'] = prefix
    if uses_wine(config):
        # Wine prefers its own version.dll to the game folder's unless told otherwise, and WSMod is the game folder's
        overrides = [environment.get('WINEDLLOVERRIDES', ''), 'version=n,b']
        environment['WINEDLLOVERRIDES'] = ';'.join(override for override in overrides if override)
    words = shlex.split(config['launch']) + [config['exe']]
    with open(os.path.join(run_folder, 'game.log'), 'wb') as log:
        game = subprocess.Popen(words, cwd=game_folder, env=environment, stdout=log, stderr=subprocess.STDOUT,
                                stdin=subprocess.DEVNULL, start_new_session=True)
        print(f"game: started from the view ({' '.join(words)})")
        try:
            return game.wait(timeout=config['time_limit_seconds']), False
        except subprocess.TimeoutExpired:
            os.killpg(game.pid, signal.SIGKILL)
            stop_prefix(config, prefix)  # under Wine the game is the prefix's, not the launch command's
            return game.wait(), True


def judge(game_folder, exit_code, timed_out):
    """Works out how the run went from wsmod.log: whether the agent ran, the last stage it reported, the connections
    its guard refused, and which WSMod features ran.

    Args:
        game_folder: The view's client folder.
        exit_code: The game's exit code.
        timed_out: Whether the time limit ran out.
    Returns:
        A dict for summary.json: passed (bool), verdict (text), and what the run reported.
    """
    summary = {'exit_code': exit_code, 'timed_out': timed_out}
    try:
        with open(os.path.join(game_folder, 'wsmod.log'), encoding='utf-8', errors='replace') as log:
            text = log.read().replace('\r\n', '\n')
    except OSError:
        text = ''
    summary['features_ran'] = FEATURE_RAN.findall(text)
    summary['refused_connections'] = list(dict.fromkeys(REFUSED_LINE.findall(text)))
    stages = [{'stage': stage, 'detail': detail} for stage, detail in STAGE_LINE.findall(text)]
    summary['stages'] = stages
    if AGENT_LOADED not in text:
        return dict(summary, passed=False, verdict='the agent never ran (no agent lines in wsmod.log): the game did '
                                                   "not load the view's version.dll, or WSMod did not load the agent")
    if not stages:
        return dict(summary, passed=False, verdict='the agent reported no stage (see wsmod.log)')
    last = stages[-1]
    detail = f" ({last['detail']})" if last['detail'] else ''
    if last['stage'] == 'passed':
        return dict(summary, passed=True, verdict='passed')
    if timed_out:
        return dict(summary, passed=False, verdict=f"the time limit ran out at stage {last['stage']}{detail}")
    if last['stage'] == 'refused':
        return dict(summary, passed=False, verdict=f"the agent refused the run{detail}")
    return dict(summary, passed=False, verdict=f"the game ended at stage {last['stage']}{detail}")


def main():
    """Runs one test as the module docstring says.

    Returns:
        The exit code: 0 passed, 1 did not pass, 2 could not be run.
    """
    parser = argparse.ArgumentParser(description='Run the game once against a local Bezgelor server, as a test.')
    parser.add_argument('--config', default=os.path.join(HERE, 'test_launcher.ini'),
                        help='the launcher settings (default: test_launcher.ini next to this script)')
    parser.add_argument('--keep', action='store_true',
                        help="keep the view's links and the prefix copy after the run (to start it again by hand)")
    arguments = parser.parse_args()

    server = None
    config = None
    view = None
    game_folder = None
    prefix = None
    try:
        config = read_config(arguments.config)
        agent_version = read_mark(config['agent'], AGENT_MARK, 'the agent (meson compile -C buildDir builds it)')
        version = read_mark(config['wsmod_dll'], WSMOD_MARK, "WSMod's version.dll")
        run_folder = make_run_folder(config['output_dir'])
        view = os.path.join(run_folder, 'client')
        game_folder, links = make_view(config, view, version)
        print(f'run: {run_folder}')
        print(f"view: {links} links to the install, WSMod {version}, {AGENT_NAME} ({agent_version}), "
              f"the run's own settings")
        prefix = prepare_prefix(config, run_folder)
        server = start_server(config, run_folder)
        email, password = make_account(config, run_folder)
        exit_code, timed_out = run_game(config, game_folder, run_folder, prefix, email, password)
        summary = judge(game_folder, exit_code, timed_out)
    except LauncherError as error:
        print(f'test_launcher: {error}', file=sys.stderr)
        return 2
    finally:
        if config:
            stop_server(config, server)
            stop_prefix(config, prefix)
        if prefix and config and config['fresh_prefix'] and not arguments.keep:
            shutil.rmtree(prefix)  # the run's own copy, inside its folder
        if view and os.path.isdir(view) and not arguments.keep:
            remove_links(view, game_folder or view)

    with open(os.path.join(run_folder, 'summary.json'), 'w') as summary_file:
        json.dump(summary, summary_file, indent=2)
        summary_file.write('\n')
    print(f"game: exited with code {summary['exit_code']}{' (the time limit ran out)' if timed_out else ''}")
    for refused in summary['refused_connections']:
        print(f'guard: the game tried to connect to {refused}, off the allowed networks: refused')
    print(f"run: {'PASSED' if summary['passed'] else 'NOT PASSED'}: {summary['verdict']}")
    return 0 if summary['passed'] else 1


if __name__ == '__main__':
    sys.exit(main())
