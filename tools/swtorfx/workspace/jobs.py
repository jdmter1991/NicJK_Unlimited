"""Long work, one after the other in a thread of its own; the page asks how far it is."""

from __future__ import annotations

import queue
import subprocess
import sys
import threading
import time
import traceback
from typing import Callable, Dict, List, Optional

from . import Refused

KEPT = 50
LOW = getattr(subprocess, "BELOW_NORMAL_PRIORITY_CLASS", 0) | getattr(subprocess, "CREATE_NO_WINDOW", 0)


class Cancelled(Exception):
    pass


class Job:
    def __init__(self, number: int, name: str, work: Callable[["Job"], object], what: str = ""):
        self.id, self.name, self.work, self.what = str(number), name, work, what
        self.state, self.text, self.part = "waiting", "", 0.0
        self.result: object = None
        self.error = ""
        self.began = self.ended = 0.0
        self.stop = threading.Event()

    def progress(self, text: str, part: Optional[float] = None):
        """What is done now and how much is done. Ends the job here when it was cancelled."""
        if self.stop.is_set():
            raise Cancelled()
        self.text = text
        if part is not None:
            self.part = part

    def run(self, args: List[str], cwd: str, env: Optional[dict] = None, seconds: float = 900, line: Callable[[str], None] = lambda s: None) -> int:
        """A program without a window; line() gets each line it prints. It ends with the job. Its standard input stays empty and is closed when
        this process ends, however that happens: a program that watches it (export.main) then ends too."""
        p = subprocess.Popen(args, cwd=cwd, env=env, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                             text=True, encoding="utf-8", errors="replace", creationflags=LOW)
        reader = threading.Thread(target=lambda: [line(s.rstrip("\r\n")) for s in p.stdout], daemon=True)
        reader.start()
        end = time.monotonic() + seconds
        try:
            while p.poll() is None:
                if self.stop.wait(0.1):
                    raise Cancelled()
                if time.monotonic() > end:
                    raise Refused(f"the program did not end within {seconds:g} s", 500, "too-long")
        finally:
            if p.poll() is None:
                p.kill()
                p.wait()
            reader.join(5)
            p.stdin.close()
            p.stdout.close()
        return p.returncode

    def as_dict(self) -> dict:
        return {"id": self.id, "name": self.name, "state": self.state, "text": self.text, "part": round(self.part, 3), "result": self.result,
                "error": self.error, "seconds": round((self.ended or time.time()) - self.began, 1) if self.began else 0}


class Jobs:
    def __init__(self):
        self.all: Dict[str, Job] = {}
        self.lock = threading.Lock()
        self.queue: "queue.Queue[Optional[Job]]" = queue.Queue()
        self.count = 0
        self.thread = threading.Thread(target=self._loop, name="jobs", daemon=True)
        self.thread.start()

    def start(self, name: str, work: Callable[[Job], object], what: str = "") -> Job:
        """A job that has not ended yet is not started twice: the same request (what) gets the same job, another one of this name is refused.
        One that was told to stop does not count."""
        with self.lock:
            for j in self.all.values():
                if j.name == name and j.state in ("waiting", "running") and not j.stop.is_set():
                    if j.what == what:
                        return j
                    raise Refused(f'"{name}" is being made already, out of something else: wait for it, stop it or take another name', 409, "busy")
            self.count += 1
            j = self.all[str(self.count)] = Job(self.count, name, work, what)
            for old in [k for k, x in self.all.items() if x.ended][:-KEPT]:
                del self.all[old]
        self.queue.put(j)
        return j

    def get(self, id_: str) -> Job:
        j = self.all.get(id_)
        if j is None:
            raise Refused("there is no such job", 404, "no-job")
        return j

    def cancel(self, id_: str) -> Job:
        j = self.get(id_)
        j.stop.set()
        return j

    def active(self) -> List[dict]:
        return [j.as_dict() for j in list(self.all.values()) if j.state in ("waiting", "running")]

    def close(self):
        for j in list(self.all.values()):
            j.stop.set()
        self.queue.put(None)
        self.thread.join(10)

    def _loop(self):
        while True:
            j = self.queue.get()
            if j is None:
                return
            j.began = time.time()
            j.state = "running"
            try:
                j.progress("", 0)
                j.result = j.work(j)
                j.part, state = 1.0, "done"
            except Cancelled:
                state = "cancelled"
            except Refused as e:
                j.error, state = str(e), "failed"
            except Exception as e:                  # the page gets the kind of the error, the console all of it
                traceback.print_exc(file=sys.stderr)
                j.error, state = f"an error in the workspace ({type(e).__name__}); its console has the details", "failed"
            j.work = None                           # (what it held in memory)
            j.ended, j.state = time.time(), state
