// The game's own GPS line (the red route to the waypoint). MAP::_FIND_CLOSEST_GPS_POSITION gives the point of the live
// route closest to any spot, along the whole route, not only near Arthur (22.11: true while a waypoint is set; on 17.11
// it said false because no waypoint was set). The line is walked ahead of Arthur in short steps and the horse (or the
// team) follows those points: the same roads, bends and turns as the red line. Replaces the invisible pacer cart.
#pragma once
#include <string>
#include <vector>

#include "sdk/invoker.h"

namespace tg::gpsline {

bool start(const Vector3& me, const Vector3& target);  // false: no GPS route
bool walkingLeg(const Vector3& me, const Vector3& target, float length, Vector3& out, bool& turn);
// the far end of the live GPS route (a job's / mission's route with no waypoint, 25.11): walked from the point nearest
// Arthur, first the way he faces, the other way if that runs out right behind him; false: no route
bool findEnd(const Vector3& me, float headingDeg, Vector3& end, float& length);
void stop();
bool active();
void tick(const Vector3& me);                    // walks the line further ahead, notices a new route
bool nextPoint(const Vector3& me, Vector3& out);  // the line point to head for
bool onLine(const Vector3& me);                   // Arthur rides on the line (a few metres off at most)
void pointsAhead(std::vector<Vector3>& out);      // the walked line points not reached yet (traffic's frame)
bool done(const Vector3& me);                     // the line ends here, short of the waypoint (a waypoint off the road)
bool lost();                                      // the GPS route went away
std::string describe();                           // one line for logs and tests

}  // namespace tg::gpsline
