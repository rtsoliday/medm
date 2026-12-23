#pragma once

#include <QString>
#include <QtGlobal>

#include <cadef.h>

/* Channel Access exception handling.
 *
 * A CA client that installs no exception handler gets the one built into the
 * CA client library. That one prints the exception and then calls abort()
 * unless the status is a success or a warning, so a single error-level
 * exception from an IOC or a gateway would end QtEDM and every display it
 * owns. MEDM installs medmCAExceptionHandlerCb (medm/medmCA.c) for the same
 * reason. The handler here posts the exception to the Message Window and
 * to stderr, and lets QtEDM carry on. */

/* Decides which exceptions are reported in full, so that a server that sends
 * them continuously cannot flood the log.
 *
 * MEDM stops handling exceptions after its 25th and hands them back to the
 * library. QtEDM instead limits the reports in each time window and keeps
 * its handler installed: a display manager runs for weeks, a later and
 * unrelated problem should still be reported, and the library's handler must
 * never get the chance to abort the process. */
class CaExceptionRateLimiter
{
public:
  struct Decision
  {
    /* Report this exception in full. */
    bool report = false;
    /* This is the first exception over the limit in the current window. */
    bool announceLimit = false;
    /* Exceptions that went unreported since the last full report. Only set
     * together with report. */
    quint64 notShownBefore = 0;
  };

  CaExceptionRateLimiter(int maxReportsPerWindow, qint64 windowMs);

  /* nowMs comes from a monotonic clock. */
  Decision next(qint64 nowMs);

private:
  int maxReportsPerWindow_;
  qint64 windowMs_;
  bool started_ = false;
  qint64 windowStartMs_ = 0;
  int countInWindow_ = 0;
  quint64 notShown_ = 0;
};

namespace CaExceptionHandler {

constexpr int kMaxReportsPerWindow = 25;
constexpr qint64 kWindowMs = 60000;

/* Installs the handler on the calling thread's CA context and returns the CA
 * status. */
int install();

/* The callback given to ca_add_exception_event(). CA calls it on one of its
 * own threads. */
void handle(struct exception_handler_args args);

/* The text reported for one exception. */
QString describe(const struct exception_handler_args &args);

/* The number of exceptions received since QtEDM started, reported or not. */
quint64 exceptionCount();

/* Called, on CA's thread, with the channel of every write the server
 * refused. A write made without a completion callback is refused this way,
 * some time after the call that made it returned success. Pass nullptr to
 * remove the hook. */
using WriteRejectedHook = void (*)(chid channel);
void setWriteRejectedHook(WriteRejectedHook hook);

/* Whether status is how a server says that it does not accept a monitor's
 * event mask. The value and alarm mask is accepted by every server, so this
 * means the property mask, DBE_PROPERTY. Servers written before that mask
 * existed answer ECA_BADMASK. The Java server of the Arinax MD3
 * diffractometer answers ECA_BADMONID. An IOC sends ECA_BADMONID only when
 * asked to cancel a monitor it does not have, which should not happen. If it
 * did, later channels of that IOC would only miss changes to their limits. */
bool isMonitorRefusal(long status);

/* The server named in the context the CA library gives an error that it
 * cannot match to a request, "host=<name or address>:<port> ctx=<text>", or
 * an empty string for any other context. */
QString serverFromContext(const char *context);

/* Called, on CA's thread, with the server of every refused monitor that the
 * CA library could not match to its subscription. The ones it can match are
 * reported to the subscription's own callback. Pass nullptr to remove the
 * hook. */
using MonitorRefusedHook = void (*)(const QString &server);
void setMonitorRefusedHook(MonitorRefusedHook hook);

}  // namespace CaExceptionHandler
