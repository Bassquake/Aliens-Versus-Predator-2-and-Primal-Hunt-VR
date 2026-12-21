// VRUpdateCheck.h: asks GitHub in the background whether a newer release of the VR mod is out,
// for the main menu to show (avp2xr.ini UpdateCheck)

#ifndef __VRUPDATECHECK_H__
#define __VRUPDATECHECK_H__

// This build's version, compared with the tag of the latest GitHub release ("0.6", "0.7"...).
// Raise it to the new tag when making a release.
#define AVP2VR_VERSION "0.7"

// The page the main menu points to
#define AVP2VR_RELEASES_URL "github.com/Bassquake/Aliens-Versus-Predator-2-and-Primal-Hunt-VR/releases"

// Starts the check on its own thread (once; later calls do nothing)
void VRUpdate_Start();

// The newer release's tag once the check has found one, else 0
const char* VRUpdate_GetNewVersion();

// True the first time it's asked after a newer release was found: show the popup then
bool VRUpdate_TakePopup();

#endif
