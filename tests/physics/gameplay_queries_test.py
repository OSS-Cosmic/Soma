"""Compile and execute the production ray filter against deterministic contacts."""
import pathlib
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
source = (ROOT / 'soma/src/game/Hpl3ScriptGameplayPhysics.cpp').read_text()
ray = source[source.index('struct ClosestRay'):source.index('iPhysicsBody *ClosestBody')]
fixture = r'''
#include <cassert>
#include <limits>
struct cVector3f { float x; cVector3f(float n=0):x(n){} };
struct iPhysicsBody {
 bool collide=true,character=false,charCollide=true; float mass=1;
 bool GetCollide(){return collide;} bool IsCharacter(){return character;}
 bool GetCollideCharacter(){return charCollide;} float GetMass(){return mass;}
};
struct cPhysicsRayParams { float mfDist; cVector3f mvNormal; };
struct iPhysicsRayCallback {
 virtual bool BeforeIntersect(iPhysicsBody*)=0;
 virtual bool OnIntersect(iPhysicsBody*,cPhysicsRayParams*)=0;
};
'''
main = r'''
int main() {
 ClosestRay ray; iPhysicsBody near,far,ignored;
 cPhysicsRayParams p{8,3},q{2,4};
 ray.OnIntersect(&far,&p); ray.OnIntersect(&near,&q); ray.OnIntersect(&far,&p);
 assert(ray.body==&near && ray.distance==2 && ray.normal.x==4);
 ignored.character=true; assert(!ray.BeforeIntersect(&ignored));
 ignored.character=false; ignored.collide=false; assert(!ray.BeforeIntersect(&ignored));
 ray.characterCollider=true; near.charCollide=false; assert(!ray.BeforeIntersect(&near));
 near.charCollide=true; ray.dynamic=false; assert(!ray.BeforeIntersect(&near));
 near.mass=0; assert(ray.BeforeIntersect(&near));
 assert(!ray.BeforeIntersect(nullptr));
 ClosestRay miss; assert(!miss.body);
}
'''
gravity_source = (ROOT / 'HPL2/core/sources/impl/PhysicsBodyNewton.cpp').read_text()
condition = next(line.strip()[4:-1] for line in gravity_source.splitlines() if 'if (pRigidBody->mbGravity &&' in line)
fixture += r'''
struct GravityBody {
 bool mbGravity,underwater,noGravity;
 bool GetIsUnderwater(){return underwater;}
 bool GetNoGravityWhenUnderwater(){return noGravity;}
};
'''
main = main.replace(' ClosestRay ray;', '''
 for(int mask=0;mask<8;++mask) {
  GravityBody b{bool(mask&1),bool(mask&2),bool(mask&4)};
  auto *pRigidBody=&b;
  bool applied=''' + condition + ''';
  assert(applied == (b.mbGravity && (!b.underwater || !b.noGravity)));
 }
 ClosestRay ray;''')
with tempfile.TemporaryDirectory() as tmp:
    path = pathlib.Path(tmp)
    (path / 'test.cpp').write_text(fixture + ray + main)
    subprocess.run(['c++', '-std=c++20', str(path / 'test.cpp'), '-o', str(path / 'test')], check=True)
    subprocess.run([str(path / 'test')], check=True)
prop_source = (ROOT / 'soma/src/game/LuxProp.cpp').read_text()
start = prop_source.index('if(mbCharCollisionUntilStopped &&')
end = prop_source.index('\n\t///////////////////////', start)
update = prop_source[start:end]
program = r'''
#include <cassert>
#include <vector>
struct Velocity { float value; float Length(){return value;} };
struct Body {
 bool collision=true; Velocity linear{1},angular{1};
 Velocity GetLinearVelocity(){return linear;} Velocity GetAngularVelocity(){return angular;}
 void SetCollideCharacter(bool b){collision=b;}
};
struct Settings { bool mbCollideCharacter; };
struct Prop {
 bool mbCharCollisionUntilStopped=true,mbCheckOutsidePlayer=false;
 std::vector<Body*> mvBodies;
 std::vector<Settings> mvDefaultBodySettings;
 void Update() {
''' + update + r'''
 }
};
int main() {
 Body originallyDisabled,originallyEnabled;
 Prop p; p.mvBodies={&originallyDisabled,&originallyEnabled};
 p.mvDefaultBodySettings={{false},{true}};
 p.Update(); assert(p.mbCharCollisionUntilStopped && originallyDisabled.collision);
 originallyDisabled.linear.value=0;
 p.mbCheckOutsidePlayer=true; p.Update(); assert(originallyDisabled.collision);
 p.mbCheckOutsidePlayer=false; p.Update();
 assert(!originallyDisabled.collision && originallyEnabled.collision && !p.mbCharCollisionUntilStopped);
}
'''
with tempfile.TemporaryDirectory() as tmp:
    path = pathlib.Path(tmp)
    (path/'prop.cpp').write_text(program)
    subprocess.run(['c++','-std=c++20',str(path/'prop.cpp'),'-o',str(path/'prop')],check=True)
    subprocess.run([str(path/'prop')],check=True)
print('gameplay ray, gravity, and temporary character collision: PASS')
