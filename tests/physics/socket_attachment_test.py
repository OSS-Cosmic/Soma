"""Run the production socket attachment (the corpse's gristle and cortex chip in Omicron) on a small fixture."""
from pathlib import Path
import subprocess
import tempfile
ROOT=Path(__file__).resolve().parents[2]
s=(ROOT/'soma/src/game/LuxEntityReflect.cpp').read_text()
e=(ROOT/'soma/src/game/Hpl3ScriptEntity.cpp').read_text()
def function(s,signature,tail=''):
    start=s.index(signature)
    brace=s.index('{',start); depth=1; end=brace+1
    while depth:
        depth += (s[end]=='{')-(s[end]=='}'); end+=1
    return s[start:end]+tail+'\n'
fixture=r'''
#include <cassert>
#include <cmath>
#include <map>
#include <optional>
#include <string>
#include <vector>
using tString=std::string;
struct cVector3f {
 float x,y,z; cVector3f(float v=0):x(v),y(v),z(v){} cVector3f(float a,float b,float c):x(a),y(b),z(c){}
 cVector3f operator-(cVector3f b)const{return {x-b.x,y-b.y,z-b.z};}
 cVector3f operator+(cVector3f b)const{return {x+b.x,y+b.y,z+b.z};}
 bool operator==(const cVector3f &b)const{return x==b.x&&y==b.y&&z==b.z;}
};
// A turn about y followed by a move.
struct cMatrixf {
 float a=0; cVector3f t; static const cMatrixf Identity;
 cVector3f GetTranslation()const{return t;} void SetTranslation(cVector3f v){t=v;}
 bool operator==(const cMatrixf &b)const{return a==b.a&&t==b.t;}
};
const cMatrixf cMatrixf::Identity{};
using ScriptMatrix=cMatrixf;
cVector3f Turn(float a,cVector3f v){return {std::cos(a)*v.x+std::sin(a)*v.z,v.y,-std::sin(a)*v.x+std::cos(a)*v.z};}
namespace cMath {
 cMatrixf MatrixMul(const cMatrixf &l,const cMatrixf &r){return {l.a+r.a,Turn(l.a,r.t)+l.t};}
 cMatrixf MatrixInverse(const cMatrixf &m){return {-m.a,Turn(-m.a,cVector3f(0)-m.t)};}
 cMatrixf MatrixTranslate(cVector3f v){return {0,v};}
}
struct cNode3D{cMatrixf m; const cMatrixf &GetWorldMatrix(){return m;}};
struct iPhysicsBody{cMatrixf m; float mass=0; float GetMass(){return mass;}};
struct cLuxStateArchive{
 bool loading; std::map<tString,int> &seen; bool old=false;
 bool IsLoading(){return loading;}
 template<class T> void Var(const char *n,T&){if(!loading) seen[n]=1;}
};
struct cLuxMap; struct iLuxEntity;
struct iLuxEntityComponent{iLuxEntity *mpEntity; iLuxEntityComponent(iLuxEntity *e,int):mpEntity(e){}
 virtual ~iLuxEntityComponent(){} virtual void Update(float){} virtual void SerializeState(cLuxStateArchive&){}};
struct cLuxEntityScript{int calls=0; void OnAttachmentUpdate(const cMatrixf&){++calls;}};
enum {eLuxEntityType_Prop,eLuxEntityType_Area};
struct iLuxEntity{
 tString name; int id; cLuxMap *map; iPhysicsBody body; cNode3D socket; cVector3f goal; cLuxEntityScript *script=nullptr;
 std::vector<iLuxEntityComponent*> c; int bodyDetached=0;
 iLuxEntity(tString n,int i,cLuxMap *m):name(n),id(i),map(m){} ~iLuxEntity(){for(auto *x:c) delete x;}
 const tString &GetName(){return name;} int GetID(){return id;} cLuxMap *GetMap(){return map;}
 auto &GetComponents(){return c;} void AddComponent(iLuxEntityComponent *x){c.push_back(x);}
 cLuxEntityScript *GetScriptComponent(){return script;} int GetEntityType(){return eLuxEntityType_Prop;}
 static cMatrixf GetAttachmentMovement(const cMatrixf &n,const cMatrixf &p){return cMath::MatrixMul(n,cMath::MatrixInverse(p));}
 void DetachFromParent(){++bodyDetached;}
 void OnAttachmentUpdate(const cMatrixf &a){goal=cMath::MatrixMul(a,{0,goal}).t;}
};
using iLuxProp=iLuxEntity; using iLuxArea=iLuxEntity;
struct cLuxMap{std::vector<iLuxEntity*> e; iLuxEntity *GetEntityByID(int i){for(auto *x:e) if(x->id==i) return x; return nullptr;}};
cLuxMap gMap;
bool Ent(iLuxEntity *e){return e;} iLuxProp *AsProp(iLuxEntity *e){return e;}
iPhysicsBody *GetMainBody(iLuxEntity *e){return &e->body;}
cMatrixf GetMatrix(iLuxEntity *e){return e->body.m;} void SetMatrix(iLuxEntity *e,const cMatrixf &m){e->body.m=m;}
cNode3D *FindSocket(iLuxEntity *p,const tString&){return p?&p->socket:nullptr;}
#define HPL_Error(...) ((void)0)
struct cLuxPlayer{void DetachFromParent(){}}; cLuxPlayer *PlayerByName(const tString&){return nullptr;}
std::vector<iLuxEntity*> Entities(const tString &n,const char*){std::vector<iLuxEntity*> r; for(auto *x:gMap.e) if(x->name.rfind(n.substr(0,n.size()-1),0)==0) r.push_back(x); return r;}
'''
code=(function(s,'struct Attachment final',';')+function(s,'Attachment *FindAttachment(')+function(s,'void AttachToSocket(iLuxEntity *e')
 +function(s,'void RemoveEntityAttachment(iLuxEntity *e')+function(s,'void UpdateEntityAttachment(iLuxEntity *e')
 +function(s,'cMatrixf Attachment::PlaceOn(')+function(s,'void Attachment::Update(float)')
 +function(s,'void RemoveSocketAttachment(')+function(s,'void UpdateSocketAttachment(')
 +function(e,'bool EntityRemoveEntityAttachment('))
main=r'''
bool Near(cVector3f a,cVector3f b){return std::abs(a.x-b.x)<1e-3f&&std::abs(a.y-b.y)<1e-3f&&std::abs(a.z-b.z)<1e-3f;}
int main(){
 iLuxEntity corpse("corpse",1,&gMap),chip("chip",2,&gMap),target("target",3,&gMap),chunk("neck_chunk_1",4,&gMap);
 gMap.e={&corpse,&chip,&target,&chunk};
 auto pose=[&](int i){corpse.socket.m={i*.01f,{i*.005f,1.8f-i*.002f,0}};};
 pose(0); chip.body.m.t={.2f,2.1f,0};
 AttachToSocket(&chip,&corpse,"brain",true,false,false);
 AttachToSocket(&target,&corpse,"brain",true,true,false);
 // The animation carries both, with the target only ever updated the way an inactive entity is.
 for(int i=1;i<100;++i){pose(i);UpdateSocketAttachment(&chip);UpdateSocketAttachment(&target);}
 assert(target.body.m==corpse.socket.m); assert(Near(chip.body.m.t,cMath::MatrixMul(corpse.socket.m,{0,{.2f,.3f,0}}).t));
 // The chip slides to where the target is while the armature still moves, then stays on it.
 chip.goal=target.body.m.t;
 for(int i=100;i<200;++i){
  cVector3f d=chip.goal-chip.body.m.t; chip.body.m.t=chip.body.m.t+cVector3f(d.x*.2f,d.y*.2f,d.z*.2f);
  pose(i);UpdateSocketAttachment(&chip);UpdateSocketAttachment(&target);
 }
 assert(Near(chip.body.m.t,target.body.m.t));
 // Locked: put back. Dynamic: pinned, its fall is not taken over.
 for(bool dynamic:{false,true}){
  chip.body.mass=dynamic; AttachToSocket(&chip,&corpse,"brain",true,false,!dynamic);
  const cVector3f at=chip.body.m.t;
  for(int i=0;i<50;++i){chip.body.m.t.y-=.1f;UpdateSocketAttachment(&chip);}
  assert(Near(chip.body.m.t,at));
 }
 // Position only: keeps its own turn and can still be moved.
 chip.body.mass=0; chip.body.m={.7f,{1,2,3}}; AttachToSocket(&chip,&corpse,"brain",false,false,false);
 chip.body.m.t.x+=1; UpdateSocketAttachment(&chip); assert(chip.body.m.a==.7f&&Near(chip.body.m.t,{2,2,3}));
 corpse.socket.m.t.y+=1; UpdateSocketAttachment(&chip); assert(chip.body.m.a==.7f&&Near(chip.body.m.t,{2,3,3}));
 // Loading: the saved offset wins over where the entity happened to be set up.
 std::map<tString,int> seen; cLuxStateArchive save{false,seen},load{true,seen};
 FindAttachment(&chip)->SerializeState(save); assert(seen["Offset"]&&seen["Locked"]);
 FindAttachment(&chip)->SerializeState(load); chip.body.m.t={9,9,9};
 UpdateSocketAttachment(&chip); assert(Near(chip.body.m.t,{2,3,3}));
 // The script's detach lets the gristle go.
 chunk.body.mass=.25f; AttachToSocket(&chunk,&corpse,"back",true,false,false);
 assert(EntityRemoveEntityAttachment("neck_chunk_*")&&chunk.bodyDetached==1);
 chunk.body.m.t={5,0,5}; UpdateSocketAttachment(&chunk); assert(chunk.body.m.t==cVector3f(5,0,5));
 UpdateSocketAttachment(&corpse); // has none
}
'''
with tempfile.TemporaryDirectory() as tmp:
    src=Path(tmp)/'test.cpp'; exe=Path(tmp)/'test'
    src.write_text(fixture+code+main)
    subprocess.run(['c++','-std=c++17','-fsanitize=address,undefined',str(src),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('socket attachment: OK')
