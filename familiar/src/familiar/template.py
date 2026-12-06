# SPDX-License-Identifier: Apache-2.0
"""Values in command templates: {name} is replaced, {{ and }} are a literal brace."""

import re

_PLACEHOLDER = re.compile(r"\{\{|\}\}|\{([^{}]*)\}")


def placeholders(template):
    """The names of the values a template uses."""
    return [m[1] for m in _PLACEHOLDER.finditer(template) if m[1] is not None]


def expand(template, values):
    def value(m):
        if m[0] == "{{":
            return "{"
        if m[0] == "}}":
            return "}"
        return values[m[1]]
    return _PLACEHOLDER.sub(value, template)
