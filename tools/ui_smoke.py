"""Exercise the embedded UI API using a disposable loopback server."""
import argparse
import json
from pathlib import Path
import socket
import subprocess
import tempfile
import time
import urllib.error
import urllib.parse
import urllib.request


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("executable",type=Path)
    args=p.parse_args()
    with socket.socket() as port_socket:
        port_socket.bind(("127.0.0.1",0))
        port=port_socket.getsockname()[1]
    with tempfile.TemporaryDirectory() as folder:
        root=Path(folder)
        proc=subprocess.Popen([str(args.executable.resolve()),"--port",str(port),
                               "--data-root",str(root),"--out-root",str(root/"runs")],
                              stdout=subprocess.DEVNULL,stderr=subprocess.PIPE,
                              creationflags=getattr(subprocess,"CREATE_NO_WINDOW",0))
        prefix=f"http://127.0.0.1:{port}"
        def fetch(path,body=None):
            req=urllib.request.Request(prefix+path,data=None if body is None else json.dumps(body).encode(),
                                       headers={"Content-Type":"application/json"})
            with urllib.request.urlopen(req,timeout=20) as response:
                return response.read()
        try:
            for _ in range(100):
                try:
                    defaults=json.loads(fetch("/api/defaults"));break
                except OSError:
                    if proc.poll() is not None:
                        raise RuntimeError("UI server exited")
                    time.sleep(.1)
            else:
                raise RuntimeError("UI server did not start")
            assert defaults["config"]["tax"]["aversion"]==1
            assert b"Tax-aware factor tilt" in fetch("/")
            assert b"async function init" in fetch("/app.js")
            try:
                fetch("/api/dataset",{"folder":"../outside"})
            except urllib.error.HTTPError as exc:
                assert exc.code==400
            else:
                raise AssertionError("Unsafe folder accepted")
            ds=json.loads(fetch("/api/dataset",{"preset":"tiny","seed":42}))
            cfg={"run":{"end_date":ds["dates"][125]}}
            job=json.loads(fetch("/api/run",{"dataset_id":ds["dataset_id"],"config":cfg,"also_agnostic":True}))["job_id"]
            q=urllib.parse.quote(job)
            deadline=time.monotonic()+60
            while time.monotonic()<deadline:
                status=json.loads(fetch("/api/status?job="+q))
                if status["state"]=="done":
                    break
                if status["state"]=="error":
                    raise RuntimeError(status["error"])
                time.sleep(.1)
            else:
                raise TimeoutError("UI backtest did not complete")
            result=json.loads(fetch("/api/result?job="+q))
            assert len(result["equity"]["date"])==126
            assert result["agnostic"]["summary"]["config_echo"]["tax"]["aversion"]==0
            for name in ["summary.json","equity_curve.csv","weights.csv","trades.csv","tax_ledger.csv","rebalance_log.csv"]:
                assert fetch("/api/file?job="+q+"&name="+name)
            print("UI API smoke test passed")
        finally:
            proc.terminate()
            try:
                proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()

if __name__=="__main__":
    main()
