"""Translate worker messages using the catalog selected by RoboMost."""
import json
import os
from pathlib import Path
import re


def load_messages():
    location = os.environ.get('ROBOMOST_SPIKE_MESSAGES')
    if not location:
        return {}
    try:
        return json.loads(Path(location).read_text(encoding='utf-8'))['messages']
    except (OSError, ValueError, KeyError):
        return {}


MESSAGES = load_messages()


def tr(source, *arguments):
    message = MESSAGES.get(source) or source
    if not arguments:
        return message
    replacements = {f'%{index}': str(value) for index, value in enumerate(arguments, start=1)}
    return re.sub(r'%[1-9][0-9]*', lambda match: replacements.get(match[0], match[0]), message)
