#pragma once
// Host stand-in for the header that components/db_ui/ui_dist.cmake generates from
// web/dist/headers.json.
#define DB_UI_CONTENT_SECURITY_POLICY "default-src 'none'; frame-ancestors 'none'"
#define DB_UI_X_CONTENT_TYPE_OPTIONS "nosniff"
#define DB_UI_REFERRER_POLICY "no-referrer"
#define DB_UI_PERMISSIONS_POLICY "camera=()"
