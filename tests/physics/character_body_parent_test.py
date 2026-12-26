"""The camera stays with a character that rides on something, and still smooths the character's own movement."""
import pathlib
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]


def function(source, name):
    start = source.index('void iCharacterBody::' + name + '(')
    return source[start:source.index('\n}\n', start) + 3]


class CharacterBodyParent(unittest.TestCase):
    def test_camera_follows_parent(self):
        source = (ROOT / 'HPL2/core/sources/physics/CharacterBody.cpp').read_text().replace('\r\n', '\n')
        program = '''#include <cassert>
#include <cmath>
#include <list>
#include <vector>
struct cVector3f {
 float x=0,y=0,z=0;
 cVector3f(float a=0):x(a),y(a),z(a){} cVector3f(float a,float b,float c):x(a),y(b),z(c){}
 cVector3f operator+(const cVector3f&o)const{return {x+o.x,y+o.y,z+o.z};}
 cVector3f operator*(float f)const{return {x*f,y*f,z*f};} cVector3f operator/(float f)const{return {x/f,y/f,z/f};}
 cVector3f&operator+=(const cVector3f&o){x+=o.x;y+=o.y;z+=o.z;return *this;}
};
typedef std::list<cVector3f> tVector3fList; typedef tVector3fList::iterator tVector3fListIt;
struct cCamera { cVector3f p; float yaw=0; void SetPosition(const cVector3f&v){p=v;} cVector3f GetPosition(){return p;}
 void SetYaw(float f){yaw=f;} float GetYaw(){return yaw;} };
struct cShape { cVector3f GetSize(){return {0.7f,2,0.7f};} };
struct cBody { cVector3f p; void SetPosition(const cVector3f&v){p=v;} };
struct iCharacterBody {
 cShape shape; cBody body; cBody *mpCurrentBody=&body, *mpConnectedBody=nullptr; cCamera *mpCamera=nullptr;
 std::vector<cShape*> mvShapes{&shape};
 cVector3f mvPosition, mvLastPosition, mvSize{0.7f,2,0.7f}, mvCameraPosAdd, mvRight{1,0,0}, mvForward{0,0,-1};
 tVector3fList mlstCameraPos, mlstEntityPos; std::list<float> mlstEntityYPositions;
 int mlCameraSmoothPosNum=10; float mfYaw=0;
 bool mbCameraUseSmoothing=true, mbCameraUpdateActive=true, mbConnectionAlignCharacterRotation=false;
 void UpdateInactiveMoveMatrix(){}
 void SetPosition(const cVector3f&, bool); void MoveWithParent(const cVector3f&); void UpdateCamera();
};
''' + function(source, 'SetPosition') + function(source, 'MoveWithParent') + function(source, 'UpdateCamera') + '''
bool Near(float a, float b){ return std::abs(a-b) < 1e-3f; }
int main() {
 const cVector3f step(0,0,-0.25f); // 15 m/s
 { // Riding: no lag, whether seen after the character or after the parent has moved.
  iCharacterBody b; cCamera c; b.mpCamera=&c;
  for(int i=0;i<60;++i){ b.UpdateCamera(); assert(Near(c.p.z,b.mvPosition.z)); b.MoveWithParent(step); assert(Near(c.p.z,b.mvPosition.z)); }
  assert(Near(b.mvPosition.z,-15) && Near(b.body.p.z,-15) && Near(b.mvLastPosition.z,-15));
 }
 { // A step up while riding is smoothed as it is on the ground.
  iCharacterBody a,b; cCamera ca,cb; a.mpCamera=&ca; b.mpCamera=&cb;
  for(int i=0;i<30;++i){
   if(i==15){ a.mvPosition.y+=0.4f; b.mvPosition.y+=0.4f; }
   a.UpdateCamera(); b.UpdateCamera(); assert(Near(ca.p.y,cb.p.y));
   if(i==15) assert(ca.p.y < 0.4f*0.5f + 1);
   b.MoveWithParent(step);
  }
  assert(Near(ca.p.y,1.4f));
 }
 { // No camera, or one that something else controls.
  iCharacterBody b; b.MoveWithParent(step); assert(Near(b.mvPosition.z,-0.25f));
  cCamera c; b.mpCamera=&c; b.mbCameraUpdateActive=false; b.MoveWithParent(step); assert(c.p.z==0);
 }
 { // The smoothed entity moves along too.
  iCharacterBody b; b.mlstEntityPos={cVector3f(1)}; b.mlstEntityYPositions={2.0f}; b.MoveWithParent(cVector3f(0,3,0));
  assert(b.mlstEntityPos.front().y==4 && b.mlstEntityYPositions.front()==5);
 }
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            cpp = pathlib.Path(tmp) / 'test.cpp'
            cpp.write_text(program)
            exe = pathlib.Path(tmp) / 'test'
            subprocess.run(['clang++', '-std=c++20', str(cpp), '-o', str(exe)], check=True)
            subprocess.run([str(exe)], check=True)


if __name__ == '__main__':
    unittest.main()
