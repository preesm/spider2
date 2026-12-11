/**
 * Copyright or © or Copr. IETR/INSA - Rennes (2020) :
 *
 * Florian Arrestier <florian.arrestier@insa-rennes.fr> (2020)
 *
 * Spider 2.0 is a dataflow based runtime used to execute dynamic PiSDF
 * applications. The Preesm tool may be used to design PiSDF applications.
 *
 * This software is governed by the CeCILL  license under French law and
 * abiding by the rules of distribution of free software.  You can  use,
 * modify and/ or redistribute the software under the terms of the CeCILL
 * license as circulated by CEA, CNRS and INRIA at the following URL
 * "http://www.cecill.info".
 *
 * As a counterpart to the access to the source code and  rights to copy,
 * modify and redistribute granted by the license, users are provided only
 * with a limited warranty  and the software's author,  the holder of the
 * economic rights,  and the successive licensors  have only  limited
 * liability.
 *
 * In this respect, the user's attention is drawn to the risks associated
 * with loading,  using,  modifying and/or developing or reproducing the
 * software by the user in light of its specific status of free software,
 * that may mean  that it is complicated to manipulate,  and  that  also
 * therefore means  that it is reserved for developers  and  experienced
 * professionals having in-depth computer knowledge. Users are therefore
 * encouraged to load and test the software's suitability as regards their
 * requirements in conditions enabling the security of their systems and/or
 * data to be ensured and,  more generally, to use and operate it in the
 * same conditions as regards security.
 *
 * The fact that you are presently reading this means that you have had
 * knowledge of the CeCILL license and that you accept its terms.
 */
/* === Include(s) === */

#include <runtime/algorithm/Runtime.h>

#ifndef _NO_BUILD_GANTT_EXPORTER

#include <scheduling/schedule/exporter/SchedXMLGanttExporter.h>
#include <scheduling/schedule/exporter/SchedSVGGanttExporter.h>
#include <api/config-api.h>

#endif

#include <scheduling/schedule/exporter/GanttTask.h>
#include <scheduling/schedule/Schedule.h>
#include <scheduling/task/Task.h>
#include <runtime/platform/RTPlatform.h>
#include <runtime/communicator/RTCommunicator.h>
#include <runtime/message/Notification.h>
#include <archi/Platform.h>
#include <api/runtime-api.h>
#include <api/config-api.h>
#include <graphs-tools/exporter/SRDAGDOTExporter.h>
#include <cstdio>

/* === Static variable === */

constexpr const char *VERTEX_TASK_COLOR = "#6C7A89";
constexpr const char *SCHEDULE_TASK_COLOR = "#F22613";
constexpr const char *TRANSFO_TASK_COLOR = "#F39C12";
constexpr const char *PARAM_TASK_COLOR = "#5333ED";
constexpr const char *MEMORY_TASK_COLOR = "#26A65B";
constexpr const char *SYNC_TASK_COLOR = "#9B59B6";

/* === Static function(s) definition === */

static u64 getTime(spider::time::time_point value, spider::time::time_point offset) {
    return static_cast<u64>(spider::time::duration::nanoseconds(offset, value));
}

/* === Function(s) definition === */

#ifndef _NO_BUILD_GANTT_EXPORTER

void spider::Runtime::exportPreExecGantt(const sched::Schedule *schedule, const std::string &path) {
    if (api::useSVGOverXMLGantt()) {
        SchedSVGGanttExporter exporter{ schedule };
        exporter.printFromPath(path + ".svg");
    } else {
        SchedXMLGanttExporter exporter{ schedule };
        exporter.printFromPath(path + ".xml");
    }
#else

    void spider::Runtime::exportPreExecGantt(const sched::Schedule *, const std::string &) {
        printer::fprintf(stderr, "Gantt exporter is not built. Recompile spider2 with -DBUILD_GANTT_EXPORTER=ON.\n");
#endif
}

void spider::Runtime::useExecutionTraces(const sched::Schedule *schedule,
                                         time::time_point offset,
#ifndef _NO_BUILD_GANTT_EXPORTER
                                         const std::string &path) {
#else
    const std::string &) {
#endif
    u64 applicationMinTime = UINT64_MAX;
    u64 applicationMaxTime = 0;
    u64 spiderTime = 0;
    u64 applicationUserTime = 0; /* == Summed actor (kernel) time across all PEs == */
#ifndef _NO_BUILD_GANTT_EXPORTER
    auto ganttTasks = factory::vector<GanttTask>();
#endif
    /* == Optional raw CSV dump of every trace event (one row per event) == */
    std::FILE *dumpFile = nullptr;
    static u64 traceDumpIteration = 0;
    if (api::traceDumpEnabled()) {
        const bool firstIteration = (traceDumpIteration == 0);
        dumpFile = std::fopen("./trace-dump.csv", firstIteration ? "w" : "a");
        if (dumpFile && firstIteration) {
            printer::fprintf(dumpFile, "iteration,pe,type,name,task_ix,start_ns,end_ns,duration_ns,wait_ns,compute_ns\n");
        }
    }
    /* == Get execution traces and update schedule info == */
    Notification notification;
    while (rt::platform()->communicator()->popTraceNotification(notification)) {
        TraceMessage msg;
        rt::platform()->communicator()->pop(msg, archi::platform()->getGRTIx(), notification.notificationIx_);
        GanttTask task;
        task.start_ = getTime(msg.startTime_, offset);
        task.end_ = getTime(msg.endTime_, offset);
        task.pe_ = notification.senderIx_;
        /* == Every event (tasks AND spider phases) extends the wall-clock span == */
        applicationMinTime = std::min(applicationMinTime, task.start_);
        applicationMaxTime = std::max(applicationMaxTime, task.end_);
        switch (notification.type_) {
            case NotificationType::TRACE_TASK: {
                const auto *schedTask = schedule->task(msg.taskIx_);
                if (schedTask) {
                    task.name_ = schedTask->name();
                    task.color_ = VERTEX_TASK_COLOR;
                    applicationUserTime += (task.end_ - task.start_);
                }
            }
                break;
            case NotificationType::TRACE_SCHEDULE:
                task.name_ = "schedule";
                task.color_ = SCHEDULE_TASK_COLOR;
                spiderTime += (task.end_ - task.start_);
                break;
            case NotificationType::TRACE_TRANSFO:
                task.name_ = "transfo";
                task.color_ = TRANSFO_TASK_COLOR;
                spiderTime += (task.end_ - task.start_);
                break;
            case NotificationType::TRACE_PARAM:
                task.name_ = "parameters";
                task.color_ = PARAM_TASK_COLOR;
                spiderTime += (task.end_ - task.start_);
                break;
            case NotificationType::TRACE_MEMORY:
                task.name_ = "memory";
                task.color_ = MEMORY_TASK_COLOR;
                spiderTime += (task.end_ - task.start_);
                break;
            case NotificationType::TRACE_SYNC:
                task.name_ = "sync";
                task.color_ = SYNC_TASK_COLOR;
                spiderTime += (task.end_ - task.start_);
                break;
            default:
                throwSpiderException("received unexpected notification type");
        }
        if (dumpFile) {
            const auto *typeStr = notificationToString(notification.type_);
            const auto rowName = task.name_.empty() ? std::string(typeStr) : task.name_;
            const auto duration = task.end_ - task.start_;
            /* == A span can only be as blocked as it is long (clock reads bracket the acquisition) == */
            const auto waitTime = std::min(msg.waitTime_, duration);
            printer::fprintf(dumpFile,
                             "%" PRIu64 ",%zu,%s,%s,%zu,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 "\n",
                             traceDumpIteration, task.pe_, typeStr, rowName.c_str(), msg.taskIx_,
                             task.start_, task.end_, duration, waitTime, duration - waitTime);
        }
#ifndef _NO_BUILD_GANTT_EXPORTER
        ganttTasks.emplace_back(std::move(task));
#endif
    }
    if (dumpFile) {
        std::fclose(dumpFile);
        traceDumpIteration++;
    }

    /* == Print exec time ==
     * Naming follows the usual time(1) convention:
     *   - "real" = wall-clock makespan = span from earliest to latest event, Spider phases included.
     *   - "user" = summed actor (kernel) time across all PEs (held in applicationUserTime). */
    const auto applicationWallTime = (applicationMinTime != UINT64_MAX && applicationMaxTime >= applicationMinTime)
                                     ? (applicationMaxTime - applicationMinTime) : u64{ 0 };
    log::info("Iteration execution information:\n");
    log::info("    >> Application exec time (real): %" PRId64" ns\n", applicationWallTime);
    log::info("    >> Application exec time (user): %" PRId64" ns\n", applicationUserTime);
    log::info("    >> Spider runtime exec time:     %" PRId64" ns\n", spiderTime);
    log::info("    >> Spider runtime overhead (%% of wall-clock): %f%%\n",
              applicationWallTime ? 100. * static_cast<double>(spiderTime) / static_cast<double>(applicationWallTime)
                                  : 0.);
    log::info("    >> Spider runtime overhead (%% of actor time): %f%%\n",
              applicationUserTime ? 100. * static_cast<double>(spiderTime) / static_cast<double>(applicationUserTime)
                                  : 0.);

    /* == Export the schedule == */
#ifndef _NO_BUILD_GANTT_EXPORTER
    if (api::exportGanttEnabled()) {
        if (api::useSVGOverXMLGantt()) {
            SchedSVGGanttExporter exporter{ schedule };
            exporter.printFromTasks(ganttTasks, path + ".svg");
        } else {
            SchedXMLGanttExporter exporter{ schedule };
            exporter.printFromTasks(ganttTasks, path + ".xml");
        }
    }
#endif
}


#ifndef _NO_BUILD_LEGACY_RT
#ifndef _NO_BUILD_GRAPH_EXPORTER
void spider::Runtime::exportSRDAG(srdag::Graph *graph, const std::string &path) {
    /* == Print the Graph == */
    auto exporter = pisdf::SRDAGDOTExporter(graph);
    exporter.printFromPath(path);
#else
void spider::Runtime::exportSRDAG(srdag::Graph *, const std::string &) {
    printer::fprintf(stderr, "Graph exporter is not built. Recompile spider2 with -DBUILD_GRAPH_EXPORTER=ON option.\n");
#endif
}

#endif
