// moontypes.h
//
// This file is part of the VSCP (https://www.vscp.org)
//
// The MIT License (MIT)
//
// Copyright (C) 2000-2026 Ake Hedman, the VSCP project <info@vscp.org>
//

#ifndef VSCPL2DRV_AUTOMATION_MOONTYPES_H
#define VSCPL2DRV_AUTOMATION_MOONTYPES_H

#include <vscp-type.h>

// The moon's CLASS1.INFORMATION types (newer than the pinned VSCP headers)
#ifndef VSCP_TYPE_INFORMATION_MOONRISE
#define VSCP_TYPE_INFORMATION_MOONRISE           89
#define VSCP_TYPE_INFORMATION_MOONSET            90
#define VSCP_TYPE_INFORMATION_NEW_MOON           91
#define VSCP_TYPE_INFORMATION_FIRST_QUARTER_MOON 92
#define VSCP_TYPE_INFORMATION_FULL_MOON          93
#define VSCP_TYPE_INFORMATION_LAST_QUARTER_MOON  94
#endif

#endif
