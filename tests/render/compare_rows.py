import os, subprocess, tempfile, sys
from pathlib import Path
cores=sorted(os.sched_getaffinity(0))
print("Affinity",cores,flush=True)
failed=False
with tempfile.TemporaryDirectory() as d:
    for n in [3,1]:
        assert len(cores)>=n
        for w in [1280,3840]:
            for k in range(3):
                files=[Path(d)/str(i) for i in range(2)]
                for mode in [k%2,1-k%2]:
                    env=dict(os.environ,LP_NUM_THREADS=str(n),REAMIER_CPU_THREADS=str(n),OMP_NUM_THREADS="1",OPENBLAS_NUM_THREADS="1")
                    p=subprocess.run(["taskset","-c",",".join(map(str,cores[:n])),"build/reamier_row_bench",str(w),str(k),str(mode),str(n),str(files[mode])],env=env,timeout=240)
                    if p.returncode:
                        print("FAIL",w,k,n,mode,p.returncode,flush=True)
                        failed=True
                        break
                else:
                    p=subprocess.run([sys.executable,"-c","""
import sys, numpy as np
a,b=[np.fromfile(f,dtype=np.float32) for f in sys.argv[1:3]]
err=np.max(np.abs(a-b))
print('DIFF',*sys.argv[3:],err,flush=True)
assert np.isfinite(err) and err<=4e-5
""",*files,str(w),str(k),str(n)])
                    if p.returncode: failed=True
assert not failed
