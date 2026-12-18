/* An add-on made for a plugin interface this program does not speak; it must be refused unread. */
#include "plugin_api.h"

PLUGIN_EXPORT uint32_t plugin_api_version(void)
{
   return PLUGIN_API_VERSION + 1u;
}

PLUGIN_EXPORT int plugin_load(const PluginHostApi* api)
{
   (void)api;
   return 1;
}
