"""Execute production OTA/reboot handlers with maintenance barrier and board guard."""
from pathlib import Path
import os, subprocess, tempfile
from ota_host_fixture import JSON_WRITER
ROOT=Path(__file__).resolve().parents[1]
src=(ROOT/'web_api.h').read_text()
def extract(name):
 start=src.index('static void '+name+'() {');i=src.index('{',start)+1;depth=1
 while depth:
  depth+=(src[i]=='{')-(src[i]=='}');i+=1
 return src[start:i]
code=r'''
#include <cassert>
#include <cstdint>
#include <cstring>
#include <string>
using String=std::string;
enum { UPLOAD_FILE_START, UPLOAD_FILE_WRITE, UPLOAD_FILE_END, UPLOAD_FILE_ABORTED };
struct HTTPUpload {int status=0;String filename="fw.bin";unsigned char*buf=nullptr;unsigned currentSize=2,totalSize=2;} upload;
struct Client {void setTimeout(unsigned){}} client;
String lastResponse;
struct Server {Client& client(){return ::client;}HTTPUpload& upload(){return ::upload;}void sendHeader(const char*,const char*){}void send(int,const char*,const String&body){lastResponse=body;} } server;
#define T2CAN_SERIAL_PRINTF(...) ((void)0)
#define T2CAN_SERIAL_PRINTLN(...) ((void)0)
#define UPDATE_SIZE_UNKNOWN 0
bool otaInProgress=false,otaSuccess=false,otaError=false, safe=true,stopped=false;
unsigned otaBytes=0,otaTotal=0,otaAttempt=0;const char*otaStage="idle";uint8_t otaUpdateError=0;bool otaUploadEnded=false;char otaErrMsg[64]={};int beginCalls=0,writes=0,endCalls=0,abortCalls=0,reboots=0;
bool prepareCanForMaintenance(){stopped=safe;return safe;}
void delay(int){}
struct Updater {bool begin(int){++beginCalls;assert(stopped);return true;}uint8_t getError(){return 12;}const char*errorString(){return "error";}unsigned write(unsigned char*,unsigned n){++writes;assert(stopped);return n;}bool end(bool=false){++endCalls;return true;}void abort(){++abortCalls;} } Update;
void restartT2CanSafely(){assert(stopped);++reboots;}
struct Esp {void restart(){assert(stopped);++reboots;}} ESP;
'''+JSON_WRITER+src[src.index('static void otaRecordFailure'):src.index('static uint8_t researchCaptureParseSlot')]+extract('httpRebootT2Can')+r'''
static void sendChunk(const char*data,size_t len){
 upload.status=UPLOAD_FILE_WRITE;
 upload.buf=reinterpret_cast<unsigned char*>(const_cast<char*>(data));
 upload.currentSize=static_cast<unsigned>(len);
 httpOtaUpload();
}
int main(){
 httpOtaStatus();assert(!stopped&&reboots==0);
 assert(lastResponse.find(String("\"board\":\"")+T2CAN_BOARD_NAME+"\"")!=String::npos);
 assert(lastResponse.find(String("\"boardId\":\"")+T2CAN_BOARD_ID+"\"")!=String::npos);
#if !T2CAN_BOARD_REQUIRE_TAG
 // Legacy untagged image (null buf) still accepted on LilyGO T-2CAN V2.
 upload.buf=nullptr;upload.currentSize=2;upload.totalSize=2;
 upload.status=UPLOAD_FILE_START;httpOtaUpload();assert(stopped&&beginCalls==1);
 upload.status=UPLOAD_FILE_WRITE;httpOtaUpload();assert(writes==1);
 upload.status=UPLOAD_FILE_END;httpOtaUpload();assert(otaSuccess&&stopped);httpOtaFinish();assert(reboots==1);
 // Maintenance barrier rejection.
 safe=false;stopped=false;upload.status=UPLOAD_FILE_START;httpOtaUpload();assert(otaError&&beginCalls==1);
 upload.status=UPLOAD_FILE_WRITE;httpOtaUpload();assert(writes==1);httpOtaFinish();assert(reboots==1);
 // Abort handling.
 safe=true;upload.status=UPLOAD_FILE_START;httpOtaUpload();upload.status=UPLOAD_FILE_ABORTED;httpOtaUpload();assert(stopped&&otaError);
 // Split-chunk matching LilyGO marker succeeds.
 {
  const int prevReboots=reboots;
  upload.status=UPLOAD_FILE_START;httpOtaUpload();
  sendChunk("xxT2CAN_HW_",11);
  sendChunk("BOARD=LILYGO_T2CAN_V2\0yy",24);
  upload.status=UPLOAD_FILE_END;httpOtaUpload();
  assert(otaSuccess&&!otaError);httpOtaFinish();assert(reboots==prevReboots+1);
 }
 // Wrong board (Waveshare) image is rejected before flash write and never reboots.
 {
  const int prevWrites=writes,prevEnds=endCalls,prevAborts=abortCalls,prevReboots=reboots;
  const String bad=String("aaT2CAN_HW_")+"BOARD=WAVESHARE_2CAN"+String("\0bb",3);
  upload.status=UPLOAD_FILE_START;httpOtaUpload();
  sendChunk(bad.data(),bad.size());
  assert(otaError&&!otaSuccess&&std::string(otaStage)=="board");
  assert(std::string(otaErrMsg)=="Wrong board firmware; expected LilyGO-T2CAN-V2");
  assert(writes==prevWrites&&abortCalls==prevAborts+1);
  upload.status=UPLOAD_FILE_END;httpOtaUpload();httpOtaFinish();
  assert(endCalls==prevEnds&&reboots==prevReboots);
 }
 stopped=false;httpRebootT2Can();assert(stopped&&reboots==3);
#else
 // Waveshare: split-chunk matching Waveshare marker succeeds.
 {
  upload.status=UPLOAD_FILE_START;httpOtaUpload();
  sendChunk("TT2CAN_HW_BO",12);
  sendChunk("ARD=WAVESHARE_2CAN\0zz",21);
  upload.status=UPLOAD_FILE_END;httpOtaUpload();
  assert(otaSuccess&&!otaError&&endCalls==1);httpOtaFinish();assert(reboots==1);
 }
 // Waveshare: LilyGO image is rejected immediately during WRITE.
 {
  const int prevWrites=writes,prevEnds=endCalls,prevAborts=abortCalls,prevReboots=reboots;
  const String bad=String("T2CAN_HW_")+"BOARD=LILYGO_T2CAN_V2"+String("\0",1);
  upload.status=UPLOAD_FILE_START;httpOtaUpload();
  sendChunk(bad.data(),bad.size());
  assert(otaError&&!otaSuccess&&std::string(otaStage)=="board");
  assert(std::string(otaErrMsg)=="Wrong board firmware; expected Waveshare-2CAN");
  assert(writes==prevWrites&&abortCalls==prevAborts+1);
  upload.status=UPLOAD_FILE_END;httpOtaUpload();httpOtaFinish();
  assert(endCalls==prevEnds&&reboots==prevReboots);
 }
 // Waveshare: legacy untagged image is rejected at END before Update.end(true).
 {
  const int prevEnds=endCalls,prevAborts=abortCalls,prevReboots=reboots;
  upload.status=UPLOAD_FILE_START;httpOtaUpload();
  sendChunk("legacy-firmware-without-board-marker",36);
  assert(!otaError);
  upload.status=UPLOAD_FILE_END;httpOtaUpload();httpOtaFinish();
  assert(otaError&&!otaSuccess&&std::string(otaStage)=="board");
  assert(std::string(otaErrMsg)=="Missing board tag; expected Waveshare-2CAN");
  assert(endCalls==prevEnds&&abortCalls==prevAborts+1&&reboots==prevReboots);
 }
 stopped=false;httpRebootT2Can();assert(stopped&&reboots==2);
#endif
}
'''
with tempfile.TemporaryDirectory(prefix='ota-maint-host-') as d:
 p=Path(d)/'test.cpp';p.write_text(code)
 for name,flags,expected_tag in [
  ('lilygo',[],b'T2CAN_HW_BOARD=LILYGO_T2CAN_V2\x00'),
  ('waveshare',['-DT2CAN_BOARD_ID="WAVESHARE_2CAN"','-DT2CAN_BOARD_NAME="Waveshare-2CAN"','-DT2CAN_BOARD_REQUIRE_TAG=1'],b'T2CAN_HW_BOARD=WAVESHARE_2CAN\x00'),
 ]:
  exe=Path(d)/f'test_{name}'
  subprocess.run([os.environ.get('CXX','c++'),'-std=c++17','-Wall','-Wextra','-Werror',*flags,str(p),'-o',str(exe)],check=True)
  raw=exe.read_bytes()
  assert raw.count(b'T2CAN_HW_BOARD=')==1, f'{name}: expected exactly 1 board marker prefix in binary, got {raw.count(b"T2CAN_HW_BOARD=")}'
  assert raw.count(expected_tag)==1, f'{name}: missing expected board marker {expected_tag!r}'
  subprocess.run([str(exe)],check=True)
print('OTA begin/write/end/abort, board guard, and reboot barrier PASS')
