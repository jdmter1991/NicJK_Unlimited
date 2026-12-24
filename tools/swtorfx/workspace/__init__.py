"""The effects and ability workspace: finds, explains, collects and packs the effects of the user's own SWTOR installation, in a page of the
browser. Nothing of the game is in this package; docs/swtorfx_workspace.md says how it is started and what it needs.
"""

import re

FORMAT = 1
RESERVED = re.compile(r"(?:con|prn|aux|nul|com[0-9]|lpt[0-9])\Z")      # Windows does not take these for a file, with any ending


class Refused(Exception):
    """Something asked for that cannot be done: the text is for the user, the status and the code are for the page."""

    def __init__(self, text: str, status: int = 400, code: str = "bad-request"):
        super().__init__(text)
        self.status, self.code = status, code
