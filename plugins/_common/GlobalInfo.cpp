#include <farplug-wide.h>
#include "GlobalInfo.h"

SHAREDSYMBOL void WINAPI GetGlobalInfoW(struct GlobalInfo *aInfo)
{
	(void)sizeof(char[((PLUGIN_SYSID) != 0) ? 1 : -1]);
	if (!aInfo)
		return;
	aInfo->StructSize    = sizeof(*aInfo);
	aInfo->MinFarVersion = (PLUGIN_MIN_FAR_VERSION);
	aInfo->Version       = (PLUGIN_VERSION);
	aInfo->SysID         = (PLUGIN_SYSID);
	aInfo->Title         = PLUGIN_TITLE;
	aInfo->Description   = PLUGIN_DESCRIPTION;
	aInfo->Author        = PLUGIN_AUTHOR;
	aInfo->UseMenuGuids  = (PLUGIN_USE_MENU_GUIDS);
}
