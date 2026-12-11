/*********************************************************************
*                   (c) SEGGER Microcontroller GmbH                  *
*                        The Embedded Experts                        *
*                           www.segger.com                           *
**********************************************************************
*                                                                    *
*         SEGGER SystemView  * Real-time application analysis        *
*              https://github.com/SEGGERMicro/SystemView             *
*                                                                    *
**********************************************************************

---------------------------END-OF-HEADER------------------------------

Purpose : SEGGER SystemView configuration file.
          Set defines which deviate from the defaults (see SEGGER_SYSVIEW_ConfDefaults.h) here.          

Additional information:
  Required defines which must be set are:
    SEGGER_SYSVIEW_GET_TIMESTAMP
    SEGGER_SYSVIEW_GET_INTERRUPT_ID
  For known compilers and cores, these might be set to good defaults
  in SEGGER_SYSVIEW_ConfDefaults.h.
  
  SystemView needs a (nestable) locking mechanism.
  If not defined, the RTT locking mechanism is used,
  which then needs to be properly configured.
*/

#ifndef SEGGER_SYSVIEW_CONF_H
#define SEGGER_SYSVIEW_CONF_H

/*********************************************************************
*
*       Defines, configurable
*
**********************************************************************
*/

/*********************************************************************
*
*       Define: SEGGER_SYSVIEW_SECTION
*
*  Description
*    Section to place the SystemView RTT Buffer into.
*  Default
*    undefined: Do not place into a specific section.
*  Notes
*    If SEGGER_RTT_SECTION is defined, the default changes to use
*    this section for the SystemView RTT Buffer, too.
*/
#if !(defined SEGGER_SYSVIEW_SECTION) && (defined SEGGER_RTT_BUFFER_SECTION)
  #define SEGGER_SYSVIEW_SECTION                  SEGGER_RTT_BUFFER_SECTION
#endif


/*********************************************************************
* TODO: Add your defines here.                                       *
**********************************************************************
*/



// Bigger SystemView buffer: variable-access tracing produces many events.
#define SEGGER_SYSVIEW_RTT_BUFFER_SIZE  4096

// USART1 runs at NVIC priority 0 and records SystemView events from its ISR.
// The default lock (SEGGER_RTT_LOCK -> BASEPRI 0x20) cannot mask priority 0,
// so a USART1 event could corrupt an event being written from main().
// Lock SystemView with PRIMASK instead (nestable: previous state restored).
#define SEGGER_SYSVIEW_LOCK()   { unsigned int _SYSVIEW_LockState;            \
                                  __asm volatile ("mrs   %0, primask \n\t"    \
                                                  "cpsid i           \n\t"    \
                                                  : "=r" (_SYSVIEW_LockState) \
                                                  :                           \
                                                  : "memory");
#define SEGGER_SYSVIEW_UNLOCK()   __asm volatile ("msr   primask, %0 \n\t"    \
                                                  :                           \
                                                  : "r" (_SYSVIEW_LockState)  \
                                                  : "memory");                \
                                }



#endif  // SEGGER_SYSVIEW_CONF_H

/*************************** End of file ****************************/
