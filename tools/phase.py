import numpy as np

def phase(depth):
    # Unit-power five-tap Hann smoothing as in phase_field(). Store one
    # circular realization as int8. A 257-sample stride visits all offsets.
    step=257
    w=np.random.default_rng(7417).normal(size=16384)
    k=np.hanning(7)[1:-1]
    smooth=sum(a*np.roll(w,-j*step) for j,a in enumerate(k/np.linalg.norm(k)))
    numbers=np.clip(np.rint(smooth*32),-127,127).astype(int)
    ramp=np.clip((np.arange(257)*(24000/512)-500)/1500,0,1)
    scales=ramp*(2048/(2*np.pi))*depth/32
    header='// ailog, phase noise in radians, depth '+str(depth)+'\n'
    header+='static constexpr int8_t harmonicNoise[16384]={\n'+''.join(','.join(map(str,row))+',\n' for row in numbers.reshape(-1,64))+'};\n'
    header+='static constexpr float phaseScale[257]={'+','.join(f'{x:.9f}f' for x in scales)+'};\n'
    sm=np.rint(.6*numbers+.2*(np.roll(numbers,257)+np.roll(numbers,-257))).astype(int)
    content='static constexpr int8_t smoothNoise[16384]={\n'+''.join(','.join(map(str,row))+',\n' for row in sm.reshape(-1,64))+'};\n'
    return header + content
