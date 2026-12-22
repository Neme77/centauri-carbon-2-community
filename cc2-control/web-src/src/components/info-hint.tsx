import type { ComponentChildren, JSX } from 'preact'
import { useId, useLayoutEffect, useRef, useState } from 'preact/hooks'
import { Icon } from '@/components/icons'

type HintTrigger = Pick<
  JSX.ButtonHTMLAttributes<HTMLButtonElement>,
  'aria-describedby' | 'onPointerEnter' | 'onPointerLeave' | 'onFocus' | 'onBlur'
>

// A small (i) that explains something in one or two sentences. Opens on hover, on click or tap (a touch screen has
// no hover) and on Enter or Space from the keyboard; Escape, a click elsewhere or leaving the button closes it.
export const InfoHint = ({
  text,
  label = text,
  align = 'left',
  subtle = false,
  action,
  ...rest
}: {
  text: string
  label?: string
  // Which edge of the (i) the text box lines up with; 'right' for an (i) at the right edge of the page.
  align?: 'left' | 'right'
  // A smaller, muted symbol for a hint that sits in a table cell.
  subtle?: boolean
  action?: (trigger: HintTrigger) => ComponentChildren
  'data-hint'?: string
}) => {
  const id = useId()
  const box = useRef<HTMLSpanElement>(null)
  const [pinned, setPinned] = useState(false)
  const [hover, setHover] = useState(false)
  const [focused, setFocused] = useState(false)
  const open = pinned || hover || focused
  const pointerEnter: JSX.PointerEventHandler<HTMLButtonElement> = e => {
    if (e.pointerType === 'mouse') setHover(true)
  }
  const pointerLeave = () => setHover(false)
  useLayoutEffect(() => {
    if (!open) return
    const away = (e: Event) => {
      if (!box.current?.contains(e.target as Node)) setPinned(false)
    }
    const onEscape = (e: KeyboardEvent) => {
      if (e.key !== 'Escape') return
      setPinned(false)
      setHover(false)
      setFocused(false)
    }
    document.addEventListener('pointerdown', away)
    document.addEventListener('keydown', onEscape, true)
    return () => {
      document.removeEventListener('pointerdown', away)
      document.removeEventListener('keydown', onEscape, true)
    }
  }, [open])
  return (
    <span
      ref={box}
      class={`relative inline-flex ${action ? 'min-w-fit flex-1 basis-3.5 items-center gap-1.5' : ''}`}
      {...rest}
    >
      {action?.({
        'aria-describedby': id,
        onPointerEnter: pointerEnter,
        onPointerLeave: pointerLeave,
        onFocus: e => setFocused(e.currentTarget.matches(':focus-visible')),
        onBlur: () => setFocused(false),
      })}
      <button
        type="button"
        class={`inline-flex ${subtle ? 'size-5' : 'size-6'} cursor-help items-center justify-center rounded-full`}
        aria-label={label}
        aria-expanded={open}
        aria-describedby={open ? id : undefined}
        onClick={() => setPinned(!pinned)}
        onPointerEnter={pointerEnter}
        onPointerLeave={pointerLeave}
      >
        <Icon n="info" class={subtle ? 'size-3.5 text-muted' : 'size-4 text-cyan'} />
      </button>
      {(open || action) && (
        <span
          id={id}
          role="tooltip"
          hidden={!open}
          class={`absolute ${action ? 'right-0 bottom-full mb-1 w-96 max-w-[calc(100vw-3rem)]' : `top-full mt-1 w-64 max-w-[calc(100vw-2rem)] ${align === 'right' ? 'right-0' : 'left-0'}`} z-30 rounded-md border border-edge bg-panel p-2 text-left text-xs font-normal whitespace-pre-line text-fg shadow-pop`}
          data-hint-text
        >
          {text}
        </span>
      )}
    </span>
  )
}
