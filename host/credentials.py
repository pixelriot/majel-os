"""MAJEL desktop keyring. Keep the original lookup attributes for existing keys."""
import subprocess

ATTRIBUTES = ('application', 'tp-phone', 'service', 'openai-api')

def _secret(action, value=None):
    command = ['secret-tool', action]
    if action == 'store':
        command.append('--label=MAJEL – OpenAI API')
    try:
        result = subprocess.run(
            [*command, *ATTRIBUTES], input=value or '', text=True,
            capture_output=True, timeout=60, check=False)
    except (OSError, subprocess.TimeoutExpired) as exc:
        raise RuntimeError('Schlüsselbund nicht erreichbar.') from exc
    if result.returncode:
        if action in ('lookup', 'clear') and result.returncode == 1 and not result.stderr.strip():
            return ''
        raise RuntimeError('Schlüsselbund nicht verfügbar oder gesperrt.')
    return result.stdout.strip()

def load():
    return _secret('lookup')

def save(key):
    _secret('store', key)

def forget():
    _secret('clear')
