// NXDN ID -> callsign (RadioID.net list; not the DMR list: NXDN IDs are 1 .. 65535 with their own registrations). A built-in table is embedded
// in the firmware (tools/build_nxdnids.py); hostdb's weekly update downloads NXDN.csv, and a good copy is kept in two alternating slots in the
// free part of the "dmrdb" partition, between the DMR table and the call log. Lookups and begin()/service() are for the main loop only.
#pragma once
#include <stddef.h>
#include <stdint.h>
class HTTPClient;

namespace nxdnid {
extern const char* const FILE_NAME;                    // "NXDN.csv", on the same server as the host files
void begin();                                          // stored list if there is a good one, else the built-in table
void service();                                        // puts a finished download into use
bool lookup(uint16_t id, char* call, size_t len);
void name(uint16_t id, char* out, size_t len);         // callsign, or "ID 12345" if it is not in the list
int  count();
int  builtinCount();
bool downloaded();                                     // a downloaded list is in use
bool storage();                                        // is there room in flash to keep a downloaded list?
bool save(HTTPClient& http);                           // update task, after a 200 answer: read, check and store the list. false = keep the old one
}
