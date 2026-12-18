"""Execute production movement and completion code with a deferred physics step."""
from pathlib import Path
import subprocess
import tempfile
ROOT=Path(__file__).resolve().parents[2]
s=(ROOT/'soma/src/game/LuxProp.cpp').read_text()
def method(name):
    start=s.index('void iLuxProp::'+name+'(')
    brace=s.index('{',start); depth=1; end=brace+1
    while depth:
        depth += (s[end]=='{')-(s[end]=='}'); end+=1
    return s[start:end]
finish_start=s.index('\tif(mbMoveLinearCallbackReady)')
brace=s.index('{',finish_start); depth=1; end=brace+1
while depth:
    depth += (s[end]=='{')-(s[end]=='}'); end+=1
finish=s[finish_start:end]
fixture=r'''
#include <cassert>
#include <cmath>
#include <functional>
#include <string>
using tString=std::string;
struct cVector3f {
 float x; cVector3f(float v=0):x(v){}
 float Length()const{return std::abs(x);}
 cVector3f operator-(cVector3f b)const{return x-b.x;}
 cVector3f operator/(float n)const{return x/n;}
 cVector3f operator*(float n)const{return x*n;}
 bool operator!=(int n)const{return x!=n;}
};
struct iPhysicsBody {
 cVector3f pos,velocity;
 cVector3f GetLocalPosition(){return pos;}
 void StaticLinearMove(cVector3f v){velocity=v;}
 void Step(float dt){pos.x+=velocity.x*dt;velocity=0;}
};
struct iScript {
 std::function<void(const tString&,const tString&)> run;
 void RunFuncString(const tString& cb,const tString& name){run(cb,name);}
};
struct Map {iScript script; iScript *GetScript(){return &script;}};
struct iLuxProp {
 Map *mpMap; tString msName="laboratory_prop",msMoveLinearCallback;
 bool mbMoveLinearCallbackReady=false,mbMoving=false,mbMovingLinear=false,mbMovingAngular=false,mbMoveCheckCollision=false;
 float mfMoveStartCount=0,mfMoveLinearSpeed=0,mfMoveLinearAcc=0,mfMoveLinearMaxSpeed=0,mfMoveLinearSlowdownDist=0;
 tString msMoveStartSound,msMoveStopSound;
 cVector3f mvMoveLinearGoal; iPhysicsBody body;
 iLuxProp(Map *m):mpMap(m){}
 void PlaySound(const char*,const tString&,bool,bool){}
 void OnStartMove(){}
 iPhysicsBody *GetMainBody(){return &body;}
 void CheckMoveCollision(cVector3f &v,float &speed,float){v=0;speed=0;}
 void MoveLinearTo(const cVector3f&,float,float,float,bool,const tString&);
 void StopMove(bool=true);
 void UpdateLinearMoving(float);
 void Finish(){
'''+finish+r'''
 }
};
'''
main=r'''
int main(){
 Map map; iLuxProp p(&map); int calls=0;
 map.script.run=[&](auto cb,auto name){assert(cb=="arrive" && name=="laboratory_prop");++calls;};
 p.MoveLinearTo(1,100,10,0,true,"arrive");
 p.UpdateLinearMoving(0);assert(!p.mbMoveLinearCallbackReady);
 p.UpdateLinearMoving(.1f);p.body.Step(.1f);
 p.UpdateLinearMoving(.1f); // Position confirms arrival after physics.
 assert(p.mbMoveLinearCallbackReady);p.StopMove(false);p.Finish();p.Finish();assert(calls==1);
 // A blocked final step must not claim arrival.
 p.body.pos=0;p.MoveLinearTo(1,100,10,0,true,"arrive");p.mfMoveLinearSpeed=10;
 p.mbMoveCheckCollision=true;p.UpdateLinearMoving(.1f);p.body.Step(.1f);p.Finish();
 assert(calls==1 && p.mbMovingLinear);
 // Replacement and explicit stop cancel the original callback.
 p.MoveLinearTo(0,1,1,0,true,"old");p.UpdateLinearMoving(.1f);
 p.MoveLinearTo(0,1,1,0,true,"");p.Finish();assert(calls==1);
 p.MoveLinearTo(0,1,1,0,true,"old");p.UpdateLinearMoving(.1f);p.StopMove();p.Finish();assert(calls==1);
 // Callback may replace the movement: the new callback must survive.
 map.script.run=[&](auto cb,auto){assert(cb=="arrive");++calls;p.MoveLinearTo(2,1,1,0,true,"next");};
 p.MoveLinearTo(0,1,1,0,true,"arrive");p.UpdateLinearMoving(.1f);p.StopMove(false);p.Finish();
 assert(calls==2 && p.mbMovingLinear && p.msMoveLinearCallback=="next");
 // No externally queued callback can outlive its prop; deletion during dispatch is safe.
 auto *dying=new iLuxProp(&map);dying->MoveLinearTo(0,1,1,0,true,"delete");dying->UpdateLinearMoving(.1f);
 map.script.run=[&](auto cb,auto name){assert(cb=="delete" && name=="laboratory_prop");delete dying;dying=nullptr;};
 dying->Finish();assert(!dying);
 auto *cancelled=new iLuxProp(&map);cancelled->MoveLinearTo(0,1,1,0,true,"never");cancelled->UpdateLinearMoving(.1f);delete cancelled;
}
'''
with tempfile.TemporaryDirectory() as tmp:
    cpp=Path(tmp)/'test.cpp';exe=Path(tmp)/'test'
    cpp.write_text(fixture+'\n'.join(method(n) for n in ['MoveLinearTo','StopMove','UpdateLinearMoving'])+main)
    subprocess.run(['c++','-std=c++20','-fsanitize=address,undefined',str(cpp),'-o',str(exe)],check=True)
    import os
    subprocess.run([str(exe)],check=True,env={**os.environ,'ASAN_OPTIONS':'detect_leaks=0'})
worldfx=(ROOT/'soma/src/game/Hpl3ScriptWorldFx.cpp').read_text()
assert 'p->MoveLinearTo(vGoal, afAcc, afMaxSpeed, afSlowDownDist, abResetSpeed, asCallback)' in worldfx
assert 'callback \'%s\' is not supported yet' not in worldfx
print('prop linear completion callbacks: PASS')
