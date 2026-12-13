/* PSFlyCast - libsmb2's configuration for its test on a PC (shell/ps5/tests/smb): the console's
 * (shell/ps5/smb/config.h), less what Linux does not have.
 *
 * Copyright 2026 Press5elect and the PSFlyCast contributors
 * SPDX-License-Identifier: LGPL-2.1-or-later */
#include "../../../smb/config.h"
#undef HAVE_SOCKADDR_LEN	/* BSD's sin_len */
#undef HAVE_SYS__IOVEC_H	/* FreeBSD's <sys/_iovec.h> */
